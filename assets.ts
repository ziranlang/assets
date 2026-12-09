import { parseJson } from "ziran";
import type { Resource } from "ziran";
import { service } from "ziran/host";

/*
 * App files opened by path at run time, for apps whose data names thousands
 * of pictures and sounds. Paths are relative to the app's folder, such as
 * "assets/speech/en/word.opus"; the result works anywhere an imported file
 * does (<img src>, 3D textures, the audio module).
 *
 *   const page = asset("assets/pages/tiger.webp");
 */

const host = service("assets");

function call(request: unknown): Record<string, unknown> | undefined {
  const reply = host(JSON.stringify(request));
  if (reply === undefined) {
    return undefined;
  }
  const parsed = parseJson(reply);
  if (!parsed.ok || typeof parsed.value !== "object" || parsed.value === null) {
    return undefined;
  }
  const value = parsed.value as Record<string, unknown>;
  return value.error === undefined ? value : undefined;
}

/** The app file at PATH as a resource, or undefined when it is missing. */
export function asset(path: string): Resource | undefined {
  const result = call({ op: "open", path: path });
  if (
    result === undefined ||
    typeof result.resource !== "number" ||
    typeof result.mime !== "string"
  ) {
    return undefined;
  }
  return { __ziranResource: result.resource, mime: result.mime };
}

/** The UTF-8 text of the app file at PATH, or undefined when it is missing. */
export function assetText(path: string): string | undefined {
  const result = call({ op: "text", path: path });
  return result !== undefined && typeof result.text === "string"
    ? result.text
    : undefined;
}
