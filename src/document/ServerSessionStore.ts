import type {
  ApiErrorPayload,
  JavaCodegenRequest,
  JavaCodegenResponse,
  RobotMetrics,
  ServerEvent,
  ServerSessionState,
  SessionStatus,
  SessionSnapshot
} from "@choreo/api";
import type {
  ProjectDocument,
  ServerRobotConfig
} from "@choreo/document";

type SessionOperationEvent = Extract<
  ServerEvent,
  { type: "session.operation" }
>;

let desktopApiOrigin: string | null = null;

export function configureDesktopApiOrigin(origin: string): void {
  desktopApiOrigin = origin;
}

export class ApiError extends Error {
  constructor(
    readonly status: number,
    readonly payload: ApiErrorPayload
  ) {
    super(payload.message);
    this.name = "ApiError";
  }
}

export class SessionOperationError extends Error {
  constructor(
    readonly code: string,
    message: string
  ) {
    super(message);
    this.name = "SessionOperationError";
  }
}

const defaultApiOrigin = (): string => {
  const configuredOrigin = import.meta.env.VITE_CHOREO_API_ORIGIN;
  return desktopApiOrigin || configuredOrigin || window.location.origin;
};

async function requestJson<T>(path: string, init?: RequestInit): Promise<T> {
  const response = await fetch(new URL(path, defaultApiOrigin()), init);
  const payload = (await response.json().catch(() => null)) as
    | ApiErrorPayload
    | T
    | null;

  if (!response.ok) {
    const errorPayload =
      payload && typeof payload === "object" && "message" in payload
        ? (payload as ApiErrorPayload)
        : { code: "HTTP_ERROR", message: response.statusText };
    throw new ApiError(response.status, errorPayload);
  }

  return payload as T;
}

function webSocketUrl(): string {
  const url = new URL("/api/v1/events", defaultApiOrigin());
  url.protocol = url.protocol === "https:" ? "wss:" : "ws:";
  return url.toString();
}

export class ServerSessionStore {
  private state: ServerSessionState = {
    status: null,
    snapshot: null,
    connected: false,
    loading: false,
    error: null,
    lastEvent: null
  };
  private listeners = new Set<() => void>();
  private socket: WebSocket | null = null;

  async generateJava(
    projectDirectory: string,
    snapshot: SessionSnapshot,
    obsoleteRoots: string[]
  ): Promise<void> {
    const body: JavaCodegenRequest = { projectDirectory, obsoleteRoots };
    await requestJson<JavaCodegenResponse>(
      `/api/v1/projects/${encodeURIComponent(snapshot.project.uuid)}/java-codegen`,
      {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "If-Match": `"revision-${snapshot.revision}"`
        },
        body: JSON.stringify(body)
      }
    );
  }
  private reconnectTimer: ReturnType<typeof setTimeout> | null = null;
  private reconnectDelay = 500;
  private started = false;
  private refreshPromise: Promise<void> | null = null;
  private sessionEpoch = 0;
  private statusRequestId = 0;
  private selectionQueue: Promise<void> = Promise.resolve();
  private requestedProjectId: string | null = null;
  private requestedRevision: number | null = null;
  private completedShutdowns = new Map<string, SessionOperationEvent>();
  private pendingShutdownToken: string | null = null;
  private shutdownWaiters = new Map<
    string,
    {
      resolve: (event: SessionOperationEvent) => void;
      reject: (error: Error) => void;
    }
  >();

  readonly subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  };

  readonly getSnapshot = (): ServerSessionState => this.state;

  clearError(): void {
    this.update({ error: null });
  }

  start(): void {
    if (this.started) {
      return;
    }
    this.started = true;
    this.connect();
  }

  stop(): void {
    this.started = false;
    if (this.reconnectTimer !== null) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    this.socket?.close();
    this.socket = null;
    this.update({ connected: false });
    this.rejectShutdownWaiters();
  }

  async openProject(path?: string): Promise<string> {
    const accepted = await requestJson<{ operationId: string }>(
      "/api/v1/session/open",
      {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(
          path === undefined ? { source: "picker" } : { source: "path", path }
        )
      }
    );
    return accepted.operationId;
  }

  async createNewProject(project: ProjectDocument): Promise<string> {
    const accepted = await requestJson<{ operationId: string }>(
      "/api/v1/session/new",
      {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "Idempotency-Key": crypto.randomUUID()
        },
        body: JSON.stringify({ project })
      }
    );
    return accepted.operationId;
  }

  async save(projectPath?: string): Promise<string> {
    const accepted = await requestJson<{ operationId: string }>(
      "/api/v1/session/save",
      {
        method: "POST",
        ...(projectPath === undefined
          ? {}
          : {
              headers: { "Content-Type": "application/json" },
              body: JSON.stringify({ projectPath })
            })
      }
    );
    return accepted.operationId;
  }

  async shutdown(
    discard = false,
    chooseSavePath?: () => Promise<string | null>,
    beforeClose?: (
      projectDirectory: string,
      snapshot: SessionSnapshot
    ) => Promise<void>
  ): Promise<void> {
    if (!discard) {
      this.pendingShutdownToken = null;
    }
    let event = await this.requestShutdown({
      discard,
      requestSavePath: !discard && chooseSavePath !== undefined,
      ...(!discard && beforeClose ? { prepare: true } : {}),
      ...(discard && this.pendingShutdownToken !== null
        ? { resumeOperationId: this.pendingShutdownToken }
        : {})
    });
    const shutdownToken = this.pendingShutdownToken;
    if (event.status === "needs_save_path") {
      if (!chooseSavePath) {
        throw new Error("A project save picker is required.");
      }
      const path = await chooseSavePath();
      event = await this.requestShutdown({
        resumeOperationId: event.operationId,
        ...(path === null
          ? { discard: true }
          : { projectPath: path, ...(beforeClose ? { prepare: true } : {}) })
      });
    }
    if (event.status !== "succeeded") {
      throw new SessionOperationError(
        event.error?.code ?? "OPERATION_FAILED",
        event.error?.message ?? event.message ?? "Closing failed."
      );
    }
    if (beforeClose && !Number.isSafeInteger(event.revision)) {
      const status = await requestJson<SessionStatus>("/api/v1/session/status");
      if (status.open) {
        throw new SessionOperationError(
          "SESSION_CHANGED",
          "The project changed while closing."
        );
      }
    } else if (beforeClose) {
      const [status, snapshot] = await Promise.all([
        requestJson<SessionStatus>("/api/v1/session/status"),
        requestJson<SessionSnapshot>("/api/v1/snapshot")
      ]);
      if (
        !status.open ||
        !status.projectDirectory ||
        status.projectId !== snapshot.project.uuid ||
        status.revision !== event.revision ||
        snapshot.revision !== event.revision
      ) {
        throw new SessionOperationError(
          "SESSION_CHANGED",
          "The project changed while closing."
        );
      }
      await beforeClose(status.projectDirectory, snapshot);
      if (!shutdownToken || this.pendingShutdownToken !== shutdownToken) {
        throw new SessionOperationError(
          "SESSION_CHANGED",
          "The shutdown session is no longer available."
        );
      }
      event = await this.requestShutdown({
        resumeOperationId: shutdownToken,
        finish: true
      });
      if (event.status !== "succeeded") {
        throw new SessionOperationError(
          event.error?.code ?? "OPERATION_FAILED",
          event.error?.message ?? event.message ?? "Closing failed."
        );
      }
    }
    this.pendingShutdownToken = null;
  }

  private async requestShutdown(body: {
    discard?: boolean;
    requestSavePath?: boolean;
    resumeOperationId?: string;
    projectPath?: string;
    prepare?: boolean;
    finish?: boolean;
  }): Promise<SessionOperationEvent> {
    const socket = this.socket;
    if (!this.state.connected || socket === null) {
      throw new Error("Cannot close while disconnected from the server.");
    }
    const accepted = await requestJson<{ operationId: string }>(
      "/api/v1/session/shutdown",
      {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(body)
      }
    );
    if (!body.resumeOperationId) {
      this.pendingShutdownToken = accepted.operationId;
    }
    const completed = this.completedShutdowns.get(accepted.operationId);
    this.completedShutdowns.delete(accepted.operationId);
    return (
      completed ??
      (await new Promise<SessionOperationEvent>((resolve, reject) => {
        if (!this.state.connected || this.socket !== socket) {
          reject(new Error("Connection lost while closing the application."));
          return;
        }
        this.shutdownWaiters.set(accepted.operationId, { resolve, reject });
      }))
    );
  }

  async cancelGeneration(
    projectId: string,
    trajectoryId: string,
    operationId: string
  ): Promise<void> {
    await requestJson<{
      operationId: string;
      status: string;
    }>(
      `/api/v1/projects/${encodeURIComponent(projectId)}/trajectories/${encodeURIComponent(trajectoryId)}/generations/${encodeURIComponent(operationId)}`,
      { method: "DELETE" }
    );
  }

  async selectTrajectory(
    projectId: string,
    trajectoryId: string | null
  ): Promise<void> {
    const request = this.selectionQueue.then(() =>
      requestJson(
        `/api/v1/projects/${encodeURIComponent(projectId)}/selection`,
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ trajectoryId })
        }
      )
    );
    this.selectionQueue = request.then(
      () => undefined,
      (error) => this.update({ error: this.errorMessage(error) })
    );
    await request;
  }

  async getRobotMetrics(
    projectId: string,
    type: ProjectDocument["type"],
    config: ServerRobotConfig
  ): Promise<RobotMetrics> {
    return requestJson<RobotMetrics>(
      `/api/v1/projects/${encodeURIComponent(projectId)}/robot-metrics`,
      {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ type, config })
      }
    );
  }

  async undo(): Promise<void> {
    await this.mutate("/api/v1/session/undo", "POST");
  }

  async redo(): Promise<void> {
    await this.mutate("/api/v1/session/redo", "POST");
  }

  async mutate<T = unknown>(
    path: string,
    method: "POST" | "PATCH" | "DELETE",
    body?: unknown,
    contentType = "application/json",
    expectedRevision = this.state.snapshot?.revision
  ): Promise<T> {
    const revision = expectedRevision;
    if (revision === undefined) {
      throw new Error("Open a project before editing it.");
    }

    try {
      const result = await requestJson<T>(path, {
        method,
        headers: {
          "If-Match": `"revision-${revision}"`,
          "Idempotency-Key": crypto.randomUUID(),
          ...(body === undefined ? {} : { "Content-Type": contentType })
        },
        ...(body === undefined ? {} : { body: JSON.stringify(body) })
      });
      await this.refresh();
      return result;
    } catch (error) {
      if (error instanceof ApiError && error.status === 409) {
        await this.refresh();
      }
      throw error;
    }
  }

  private connect(): void {
    if (!this.started) {
      return;
    }

    const socket = new WebSocket(webSocketUrl());
    this.socket = socket;
    socket.onopen = () => {
      if (this.socket !== socket) {
        return;
      }
      this.reconnectDelay = 500;
      this.update({ connected: true, error: null });
      void this.refresh();
    };
    socket.onmessage = (message) => {
      if (this.socket === socket) {
        this.receiveEvent(message.data);
      }
    };
    socket.onerror = () => socket.close();
    socket.onclose = () => {
      if (this.socket !== socket) {
        return;
      }
      this.socket = null;
      this.update({ connected: false });
      this.rejectShutdownWaiters();
      if (this.started && this.reconnectTimer === null) {
        this.reconnectTimer = setTimeout(() => {
          this.reconnectTimer = null;
          this.connect();
        }, this.reconnectDelay);
        this.reconnectDelay = Math.min(this.reconnectDelay * 2, 8000);
      }
    };
  }

  private rejectShutdownWaiters(): void {
    for (const waiter of this.shutdownWaiters.values()) {
      waiter.reject(
        new Error("Connection lost while closing the application.")
      );
    }
    this.shutdownWaiters.clear();
  }

  private receiveEvent(data: string): void {
    let event: ServerEvent;
    try {
      event = JSON.parse(data) as ServerEvent;
    } catch {
      return;
    }
    this.update({ lastEvent: event });

    if (
      event.type === "session.operation" &&
      event.operation === "shutdown" &&
      event.status !== "running"
    ) {
      const waiter = this.shutdownWaiters.get(event.operationId);
      if (waiter) {
        this.shutdownWaiters.delete(event.operationId);
        waiter.resolve(event);
      } else {
        this.completedShutdowns.set(event.operationId, event);
        if (this.completedShutdowns.size > 100) {
          const oldest = this.completedShutdowns.keys().next().value;
          if (oldest !== undefined) {
            this.completedShutdowns.delete(oldest);
          }
        }
      }
    }

    if (
      event.type === "generation.status" ||
      event.type === "generation.progress" ||
      event.type === "generation.finished"
    ) {
      void this.refreshStatus();
    }

    if (event.type === "session.persistence") {
      this.update({
        error: event.success
          ? null
          : (event.error?.message ?? "Automatic save failed.")
      });
      void this.refreshStatus();
      return;
    }

    if (event.type === "session.operation" && event.status === "failed") {
      this.update({
        error:
          event.error?.message ?? event.message ?? "Session operation failed."
      });
    }

    if (event.type === "generation.finished" && event.status === "failed") {
      this.update({
        error: event.error?.message ?? "Generation failed."
      });
    }

    if (event.type === "session.closed") {
      this.sessionEpoch++;
      this.statusRequestId++;
      this.requestedProjectId = null;
      this.requestedRevision = null;
      this.update({ snapshot: null, status: null });
      void this.refreshStatus();
      return;
    }

    if (
      event.type === "session.operation" &&
      event.status === "succeeded" &&
      (event.operation === "open" || event.operation === "new")
    ) {
      this.sessionEpoch++;
      this.statusRequestId++;
      this.requestedProjectId = null;
      this.requestedRevision = null;
      this.update({ snapshot: null, status: null });
      void this.refresh();
      return;
    }

    if (event.type === "document.changed") {
      if (this.requestedProjectId !== event.projectId) {
        this.requestedProjectId = event.projectId;
        this.requestedRevision = event.revision;
      } else {
        this.requestedRevision = Math.max(
          this.requestedRevision ?? event.revision,
          event.revision
        );
      }
      void this.refresh();
      return;
    }

    if (
      (event.type === "session.operation" ||
        event.type === "generation.finished") &&
      typeof event.revision === "number"
    ) {
      const projectId = this.state.status?.projectId;
      if (projectId !== null && projectId !== undefined) {
        if (this.requestedProjectId !== projectId) {
          this.requestedProjectId = projectId;
          this.requestedRevision = event.revision;
        } else {
          this.requestedRevision = Math.max(
            this.requestedRevision ?? event.revision,
            event.revision
          );
        }
      }
      void this.refresh();
    }
  }

  private async refreshStatus(): Promise<void> {
    const requestId = ++this.statusRequestId;
    try {
      const status = await requestJson<SessionStatus>("/api/v1/session/status");
      if (requestId === this.statusRequestId) {
        this.update({ status });
      }
    } catch (error) {
      if (requestId === this.statusRequestId) {
        this.update({ error: this.errorMessage(error) });
      }
    }
  }

  private refresh(): Promise<void> {
    if (this.refreshPromise !== null) {
      return this.refreshPromise;
    }

    this.update({ loading: true });
    this.refreshPromise = this.refreshUntilCurrent().finally(() => {
      this.refreshPromise = null;
      this.update({ loading: false });
    });
    return this.refreshPromise;
  }

  private async refreshUntilCurrent(): Promise<void> {
    while (true) {
      const epoch = this.sessionEpoch;
      try {
        let requestId: number;
        let status: SessionStatus;
        do {
          requestId = ++this.statusRequestId;
          status = await requestJson<SessionStatus>("/api/v1/session/status");
        } while (
          epoch === this.sessionEpoch &&
          requestId !== this.statusRequestId
        );
        if (epoch !== this.sessionEpoch) {
          continue;
        }
        if (!status.open) {
          this.requestedProjectId = null;
          this.requestedRevision = null;
          this.update({ status, snapshot: null });
          return;
        }

        const snapshot = await requestJson<SessionSnapshot>("/api/v1/snapshot");
        if (epoch !== this.sessionEpoch) {
          continue;
        }
        if (this.requestedProjectId !== snapshot.project.uuid) {
          this.requestedProjectId = snapshot.project.uuid;
          this.requestedRevision = snapshot.revision;
        }
        if (
          this.state.snapshot === null ||
          snapshot.project.uuid !== this.state.snapshot.project.uuid ||
          snapshot.revision >= this.state.snapshot.revision
        ) {
          this.update({
            ...(requestId === this.statusRequestId ? { status } : {}),
            snapshot
          });
        }
        if (
          this.requestedProjectId !== this.state.snapshot?.project.uuid ||
          this.requestedRevision === null ||
          this.state.snapshot.revision >= this.requestedRevision
        ) {
          return;
        }
      } catch (error) {
        if (epoch !== this.sessionEpoch) {
          continue;
        }
        this.update({ error: this.errorMessage(error) });
        return;
      }
    }
  }

  private errorMessage(error: unknown): string {
    return error instanceof Error ? error.message : String(error);
  }

  private update(patch: Partial<ServerSessionState>): void {
    this.state = { ...this.state, ...patch };
    this.listeners.forEach((listener) => listener());
  }
}

export const serverSession = new ServerSessionStore();
