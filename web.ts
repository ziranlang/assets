type Resource = { mime: string; bytes: Uint8Array };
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

export function prepare(host: Host, resources: Resource[]) {
  const base = assetDirectory();
  const opened = new Map<string, number>();
  const text = new Map<string, string>();
  let pathMime: ReturnType<Host["portable"]> | undefined;
  return {
    call(request: string): string {
      if (typeof request !== "string" || request.length > 4096) {
        return badRequest;
      }
      try {
        const query = JSON.parse(request);
        if (
          (query?.op !== "open" && query?.op !== "text") ||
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
        if (query.op === "text") {
          let value = text.get(path);
          if (value === undefined) {
            const bytes = read(url, 16 * 1024 * 1024);
            if (!bytes) {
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
          const bytes = read(url, 64 * 1024 * 1024);
          if (!bytes) {
            return missing;
          }
          resource = resources.push({ mime, bytes }) - 1;
          opened.set(path, resource);
        }
        return JSON.stringify({ resource, mime });
      } catch {
        return missing;
      }
    },
    dispose() {
      opened.clear();
      text.clear();
    }
  };
}
