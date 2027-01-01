type Resource = { mime: string; bytes: Uint8Array; imageBlob?: () => Promise<Blob> };
type Host = {
  portable: (name: string) => (path: string) => string | undefined;
};

const prefix = "assets/";
const missing = '{"error":"missing"}';
const badPath = '{"error":"path"}';
const badRequest = '{"error":"request"}';

function assetDirectory(): URL {
  const configured = document.querySelector<HTMLMetaElement>(
    'meta[name="ziran-assets-base"]'
  );
  const base = new URL(configured?.content || "./assets/", document.baseURI);
  // An installed extension can load its own bundled assets while offline.
  const packaged =
    base.protocol === "chrome-extension:" &&
    base.host === location.host &&
    base.protocol === location.protocol;
  if (
    (!packaged && !["http:", "https:"].includes(base.protocol)) ||
    !base.pathname.endsWith("/") ||
    base.username ||
    base.password ||
    base.search ||
    base.hash
  ) {
    throw Error("invalid browser assets directory");
  }
  return base;
}

function read(url: URL, limit: number): Uint8Array | undefined {
  // The ZX asset interface returns bytes in the same call. The browser host
  // opens individual files on demand and keeps only files the app actually uses.
  const request = new XMLHttpRequest();
  request.open("GET", url.href, false);
  request.overrideMimeType("text/plain; charset=x-user-defined");
  request.send();
  if (
    request.status !== 200 ||
    request.responseURL !== url.href ||
    request.getResponseHeader("Content-Type")?.toLowerCase().startsWith("text/html")
  ) {
    return undefined;
  }
  const source = request.responseText;
  if (source.length === 0 || source.length > limit) {
    return undefined;
  }
  const bytes = new Uint8Array(source.length);
  for (let at = 0; at < source.length; at++) {
    bytes[at] = source.charCodeAt(at) & 255;
  }
  return bytes;
}

// A page may preload a group of startup assets in one transfer. The first
// line indexes the unmodified bytes that follow. Views share the same buffer.
async function loadPack(url: URL, files: Map<string, Uint8Array>, signal: AbortSignal) {
  const response = await fetch(url, { redirect: "error", signal });
  if (response.status !== 200) {
    throw Error(`Cannot open asset pack: ${response.status}`);
  }
  const bytes = new Uint8Array(await response.arrayBuffer());
  const line = bytes.indexOf(10);
  if (line <= 0) {
    throw Error("Missing asset pack index");
  }
  const index = JSON.parse(
    new TextDecoder("utf-8", { fatal: true }).decode(bytes.subarray(0, line))
  );
  let offset = line + 1;
  if (!Array.isArray(index)) {
    throw Error("Invalid asset pack index");
  }
  for (const entry of index) {
    if (!Array.isArray(entry) || entry.length !== 2) {
      throw Error("Invalid asset pack entry");
    }
    const [path, length] = entry;
    if (
      typeof path !== "string" ||
      !path.startsWith(prefix) ||
      files.has(path) ||
      !Number.isSafeInteger(length) ||
      length < 1 ||
      length > 64 * 1024 * 1024 ||
      offset + length > bytes.length
    ) {
      throw Error("Invalid asset pack contents");
    }
    files.set(path, bytes.subarray(offset, offset + length));
    offset += length;
  }
  if (offset !== bytes.length) {
    throw Error("Unexpected bytes after asset pack");
  }
}

type ImageRead = () => Promise<Uint8Array<ArrayBuffer>>;

// An unopened group costs just its index. Concurrent requests for any of its
// pictures share the transfer and only see bytes after the whole pack validates.
function imagePacks(base: URL, signal: AbortSignal) {
  const groups = new Map<string, ImageRead>();
  const manifest = document.querySelector(
    'script[type="application/json"][data-ziran-image-packs]'
  );
  if (!manifest) {
    return groups;
  }
  for (const [href, paths] of Object.entries(JSON.parse(manifest.textContent!))) {
    const url = new URL(href, document.baseURI);
    if (!url.href.startsWith(base.href) || !Array.isArray(paths)) {
      throw Error("Invalid image pack location or index");
    }
    const files = new Map<string, Uint8Array<ArrayBuffer>>();
    let loading: Promise<void> | undefined;
    for (const path of paths) {
      if (typeof path !== "string" || !path.startsWith(prefix) || groups.has(path)) {
        throw Error("Invalid or duplicate image path");
      }
      groups.set(path, async () => {
        await (loading ??= loadPack(url, files, signal));
        const bytes = files.get(path);
        if (!bytes) {
          throw Error("Missing packed image");
        }
        return bytes;
      });
    }
  }
  return groups;
}

// The UI can request dimensions and pixels independently. Share the transfer
// and retain the encoded blob for later texture eviction and context recovery.
function picture(url: URL, mime: string, readPacked?: ImageRead): Resource {
  let pending: Promise<Blob> | undefined;
  async function load() {
    if (readPacked) {
      return new Blob([await readPacked()], { type: mime });
    }
    const response = await fetch(url, { redirect: "error" });
    if (
      response.status !== 200 ||
      response.url !== url.href ||
      response.headers.get("Content-Type")?.toLowerCase().startsWith("text/html")
    ) {
      throw Error("Missing picture");
    }
    const blob = await response.blob();
    if (!blob.size || blob.size > 64 * 1024 * 1024) {
      throw Error("Invalid picture size");
    }
    return blob.slice(0, blob.size, mime);
  }
  return {
    mime,
    bytes: new TextEncoder().encode(url.href),
    imageBlob: () => (pending ??= load())
  };
}

export function prepare(host: Host, resources: Resource[]) {
  const base = assetDirectory();
  const deferred = document.querySelector(
    'meta[name="ziran-image-assets"][content="deferred"]'
  );
  const packed = new Map<string, Uint8Array>();
  const pending = new Set<string>();
  const failed = new Set<string>();
  const lifetime = new AbortController();
  const groups = deferred ? imagePacks(base, lifetime.signal) : undefined;
  const opened = new Map<string, number>();
  const text = new Map<string, string>();
  let pathMime: ReturnType<Host["portable"]> | undefined;
  return {
    start() {
      const pack = document.querySelector<HTMLLinkElement>(
        'link[rel="preload"][data-ziran-assets]'
      );
      if (pack) {
        const url = new URL(pack.href);
        if (!url.href.startsWith(base.href)) {
          throw Error("Asset pack outside the assets directory");
        }
        return loadPack(url, packed, lifetime.signal);
      }
    },
    call(request: string): string {
      if (typeof request !== "string" || request.length > 4096) {
        return badRequest;
      }
      try {
        const query = JSON.parse(request);
        if (query?.op === "resourceText") {
          if (!Number.isInteger(query.resource)) {
            return badRequest;
          }
          const item = resources[query.resource];
          if (item?.mime !== "text/plain" || item.bytes.length > 16 * 1024 * 1024) {
            return badRequest;
          }
          return JSON.stringify({
            text: new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(
              item.bytes
            )
          });
        }
        if (
          (query?.op !== "open" && query?.op !== "ready" && query?.op !== "text") ||
          typeof query.path !== "string"
        ) {
          return badRequest;
        }
        const path = query.path;
        if (!path.startsWith(prefix) || path.length === prefix.length) {
          return badPath;
        }
        pathMime ??= host.portable("zx_assets_path_mime");
        const mime = pathMime(path);
        if (mime === undefined || (query.op === "text" && mime !== "text/plain")) {
          return badPath;
        }
        const url = new URL(
          path.slice(prefix.length).split("/").map(encodeURIComponent).join("/"),
          base
        );
        const readPacked = mime.startsWith("image/") ? groups?.get(path) : undefined;
        if (query.op === "ready") {
          if (
            packed.has(path) ||
            opened.has(path) ||
            text.has(path) ||
            failed.has(path)
          ) {
            return '{"ready":true}';
          }
          if (!pending.has(path)) {
            pending.add(path);
            const readBytes = readPacked
              ? readPacked()
              : fetch(url, { redirect: "error", signal: lifetime.signal }).then(
                  async (response) => {
                    if (
                      response.status !== 200 ||
                      response.url !== url.href ||
                      response.headers
                        .get("Content-Type")
                        ?.toLowerCase()
                        .startsWith("text/html")
                    ) {
                      throw Error("Missing asset");
                    }
                    return new Uint8Array(await response.arrayBuffer());
                  }
                );
            readBytes
              .then((bytes) => {
                if (!bytes.length || bytes.length > 64 * 1024 * 1024) {
                  throw Error("Invalid asset size");
                }
                if (!lifetime.signal.aborted) {
                  packed.set(path, bytes);
                }
              })
              .catch(() => {
                if (!lifetime.signal.aborted) {
                  failed.add(path);
                }
              })
              .finally(() => pending.delete(path));
          }
          return '{"ready":false}';
        }
        if (failed.has(path)) {
          return missing;
        }
        if (query.op === "text") {
          let value = text.get(path);
          if (value === undefined) {
            const bytes = packed.get(path) ?? read(url, 16 * 1024 * 1024);
            if (!bytes || bytes.length > 16 * 1024 * 1024) {
              return missing;
            }
            value = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(
              bytes
            );
            text.set(path, value);
          }
          return JSON.stringify({ text: value });
        }
        let resource = opened.get(path);
        if (resource === undefined) {
          if (deferred && mime.startsWith("image/") && !packed.has(path)) {
            resource = resources.push(picture(url, mime, readPacked)) - 1;
          } else {
            const bytes = packed.get(path) ?? read(url, 64 * 1024 * 1024);
            if (!bytes) {
              return missing;
            }
            resource = resources.push({ mime, bytes }) - 1;
          }
          opened.set(path, resource);
        }
        return JSON.stringify({ resource, mime });
      } catch {
        return missing;
      }
    },
    dispose() {
      lifetime.abort();
      groups?.clear();
      failed.clear();
      pending.clear();
      packed.clear();
      opened.clear();
      text.clear();
    }
  };
}
