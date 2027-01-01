import type { Resource } from "ziran";
import { service } from "ziran";
import {
  zx_assets_asset,
  zx_assets_asset_text,
  zx_assets_ready,
  zx_assets_resource_text
} from "./client.c";

/*
 * App files opened by path at run time, for apps whose data names thousands
 * of pictures and sounds. Paths are relative to the app's folder, such as
 * "assets/speech/en/word.opus"; the result works anywhere an imported file
 * does (<img src>, 3D textures, the audio module).
 *
 *   const page = asset("assets/pages/tiger.webp");
 */

const host = service("assets");
const readAsset = zx_assets_asset as (
  transport: (request: string) => string | undefined,
  path: string
) => Resource | undefined;
const readText = zx_assets_asset_text as (
  transport: (request: string) => string | undefined,
  path: string
) => string | undefined;

/** The app file at PATH as a resource, or undefined when it is missing. */
export function asset(path: string): Resource | undefined {
  return readAsset(host, path);
}

/**
 * Whether asset(path) answers without waiting for the file. The first call starts
 * reading it beside the program, so a page can appear before its large files. Ask again
 * on a later frame; a missing file is ready too.
 */
export function assetReady(path: string): boolean {
  return zx_assets_ready(host, path);
}

/** The UTF-8 text of the app file at PATH, or undefined when it is missing. */
export function assetText(path: string): string | undefined {
  return readText(host, path);
}

/** Decode a .txt?resource from the current ZX image without file or network I/O. */
export function resourceText(resource: Resource): string {
  return zx_assets_resource_text(host, resource);
}
