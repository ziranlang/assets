#include "zx/json.h"
#include "paths.h"

#include <stdlib.h>

static ZxValue field(ZxRuntime *r, ZxValue object, const char *key) {
  return zx_get(r, object, zx_utf8(r, key));
}

static ZxValue request(ZxRuntime *r, const ZxValue *args, size_t count,
                       const char *operation) {
  if (count != 2) {
    return zx_void();
  }
  ZxValue keys[] = {zx_utf8(r, "op"), zx_utf8(r, "path")};
  ZxValue values[] = {zx_utf8(r, operation), zx_lua_text(r, args[1])};
  ZxValue wire = zx_json_stringify(r, zx_object(r, keys, values, 2));
  ZxValue reply = zx_call(r, args[0], &wire, 1);
  if (reply.type != ZX_STRING) {
    return zx_void();
  }
  ZxValue parsed = zx_json_parse(r, reply, 1);
  ZxValue result = field(r, parsed, "value");
  return (result.type == ZX_OBJECT || result.type == ZX_ARRAY) &&
                 field(r, result, "error").type == ZX_VOID
             ? result
             : zx_void();
}

static ZxValue asset(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t count) {
  (void)self;
  ZxValue result = request(r, args, count, "open");
  if (result.type == ZX_VOID) {
    return result;
  }
  ZxValue resource = field(r, result, "resource");
  ZxValue mime = field(r, result, "mime");
  if (resource.type != ZX_NUMBER || mime.type != ZX_STRING) {
    return zx_void();
  }
  ZxValue keys[] = {zx_utf8(r, "__ziranResource"), zx_utf8(r, "mime")};
  ZxValue values[] = {resource, mime};
  return zx_object(r, keys, values, 2);
}

static ZxValue asset_text(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t count) {
  (void)self;
  ZxValue result = request(r, args, count, "text");
  if (result.type == ZX_VOID) {
    return result;
  }
  ZxValue text = field(r, result, "text");
  return text.type == ZX_STRING ? text : zx_void();
}

static ZxValue path_mime(ZxRuntime *r, ZxValue self, const ZxValue *args,
                         size_t count) {
  (void)self;
  if (count != 1 || !zx_asset_path_value(args[0])) {
    return zx_void();
  }
  char *path = zx_to_utf8(r, args[0]);
  ZxValue mime = zx_asset_path(path) ? zx_utf8(r, zx_asset_mime(path)) : zx_void();
  free(path);
  return mime;
}

void zx_assets_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "assets.asset", asset);
  zx_register_native(r, "assets.assetText", asset_text);
  zx_register_native(r, "assets.pathMime", path_mime);
}
