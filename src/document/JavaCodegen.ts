import type { SessionSnapshot } from "@choreo/api";
import { serverSession } from "./ServerSessionStore";

export class JavaCodegen {
  private queue: Promise<void> = Promise.resolve();
  private generation = 0;
  private error: Error | null = null;
  private location: {
    projectId: string;
    directory: string;
    root: string;
  } | null = null;
  private obsoleteRoots = new Set<string>();

  schedule(
    projectDirectory: string,
    snapshot: SessionSnapshot,
    onError: (message: string | null) => void
  ): void {
    const generation = ++this.generation;
    this.error = null;
    const root = snapshot.project.codegen.root ?? "";
    if (
      this.location?.projectId !== snapshot.project.uuid ||
      this.location.directory !== projectDirectory
    ) {
      this.obsoleteRoots.clear();
    } else if (this.location.root && this.location.root !== root) {
      this.obsoleteRoots.add(this.location.root);
    }
    this.obsoleteRoots.delete(root);
    this.location = {
      projectId: snapshot.project.uuid,
      directory: projectDirectory,
      root
    };
    this.queue = this.queue
      .then(async () => {
        if (generation !== this.generation) {
          return;
        }
        const obsoleteRoots = [...this.obsoleteRoots];
        if (root || obsoleteRoots.length > 0) {
          await serverSession.generateJava(
            projectDirectory,
            snapshot,
            obsoleteRoots
          );
        }
        if (generation === this.generation) {
          for (const obsoleteRoot of obsoleteRoots) {
            this.obsoleteRoots.delete(obsoleteRoot);
          }
          onError(null);
        }
      })
      .catch((error: unknown) => {
        if (generation === this.generation) {
          this.error = new Error(
            `Java code generation failed: ${error instanceof Error ? error.message : String(error)}`
          );
          onError(this.error.message);
        }
      });
  }

  clear(): void {
    this.generation++;
    this.error = null;
  }

  async generateFinal(
    projectDirectory: string,
    snapshot: SessionSnapshot
  ): Promise<void> {
    const generation = ++this.generation;
    this.error = null;
    const root = snapshot.project.codegen.root ?? "";
    const sameProject =
      this.location?.projectId === snapshot.project.uuid &&
      this.location.directory === projectDirectory;
    if (!sameProject) {
      this.obsoleteRoots.clear();
    }
    const obsoleteRoots = new Set(sameProject ? this.obsoleteRoots : []);
    if (sameProject && this.location?.root && this.location.root !== root) {
      obsoleteRoots.add(this.location.root);
      this.obsoleteRoots.add(this.location.root);
    }
    obsoleteRoots.delete(root);
    this.obsoleteRoots.delete(root);
    this.location = {
      projectId: snapshot.project.uuid,
      directory: projectDirectory,
      root
    };
    const work = this.queue.then(async () => {
      if (root || obsoleteRoots.size > 0) {
        await serverSession.generateJava(projectDirectory, snapshot, [
          ...obsoleteRoots
        ]);
      }
      if (generation === this.generation) {
        for (const obsoleteRoot of obsoleteRoots) {
          this.obsoleteRoots.delete(obsoleteRoot);
        }
      }
    });
    this.queue = work.catch(() => {});
    await work;
    await this.flush();
  }

  async flush(): Promise<void> {
    let pending: Promise<void>;
    do {
      pending = this.queue;
      await pending;
    } while (pending !== this.queue);
    if (this.error) {
      throw this.error;
    }
  }
}

export const javaCodegen = new JavaCodegen();
