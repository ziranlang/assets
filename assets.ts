import type { Resource } from "ziran";
import { native, service } from "ziran";

/*
 * App files opened by path at run time, for apps whose data names thousands
 * of pictures and sounds. Paths are relative to the app's folder, such as
 * "assets/speech/en/word.opus"; the result works anywhere an imported file
 * does (<img src>, 3D textures, the audio module).
 *
 *   const page = asset("assets/pages/tiger.webp");
 */

const host = service("assets");
const readAsset: (
  transport: (request: string) => string | undefined,
  path: string
) => Resource | undefined = native("assets.asset");
const readText: (
  transport: (request: string) => string | undefined,
  path: string
) => string | undefined = native("assets.assetText");

/** The app file at PATH as a resource, or undefined when it is missing. */
export function asset(path: string): Resource | undefined {
  return readAsset(host, path);
}

/** The UTF-8 text of the app file at PATH, or undefined when it is missing. */
export function assetText(path: string): string | undefined {
  return readText(host, path);
}
