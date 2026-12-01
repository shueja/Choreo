interface CloseDependencies {
  shutdown: (discard: boolean) => Promise<void>;
  confirmDiscard: (error: string) => Promise<boolean>;
  confirmForce: (error: string) => Promise<boolean>;
  close: () => Promise<void>;
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export class DesktopCloseController {
  private closing = false;

  constructor(private readonly dependencies: CloseDependencies) {}

  async requestClose(): Promise<void> {
    if (this.closing) {
      return;
    }
    this.closing = true;
    try {
      try {
        await this.dependencies.shutdown(false);
      } catch (error) {
        if (
          error instanceof SessionOperationError &&
          error.code === "SESSION_CHANGED"
        ) {
          throw error;
        }
        if (!(await this.dependencies.confirmDiscard(errorMessage(error)))) {
          return;
        }
        try {
          await this.dependencies.shutdown(true);
        } catch (discardError) {
          if (
            discardError instanceof SessionOperationError &&
            discardError.code === "SESSION_CHANGED"
          ) {
            throw discardError;
          }
          if (
            !(await this.dependencies.confirmForce(errorMessage(discardError)))
          ) {
            return;
          }
        }
      }
      await this.dependencies.close();
    } finally {
      this.closing = false;
    }
  }
}
import { SessionOperationError } from "./ServerSessionStore";
