/*
 * The native assets service: reads app files below the app's folder, each
 * once, and adds them to the program's resources so every host decoder and
 * the audio module can use them like imported files.
 */
#include "../host/services.h"
#include "../../src/zx/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Written into native builds by the Tao compiler: the entry's folder. */
extern const char zx_app_root[];

#define MAX_FILE ((size_t)64 << 20)
#define MAX_TEXT ((size_t)16 << 20)

typedef struct Opened {
  char *path;
  uint32_t resource;
  struct Opened *next;
} Opened;

typedef struct {
  ZxRuntime *runtime;
  Opened *opened;
} Assets;

static ZxValue field(ZxRuntime *runtime, ZxValue value, const char *name) {
  return value.type == ZX_OBJECT ? zx_get(runtime, value, zx_utf8(runtime, name))
                                 : zx_void();
}

static int is(ZxValue value, const char *expected) {
  if (value.type != ZX_STRING || value.heap->length != strlen(expected)) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] != (unsigned char)expected[i]) {
      return 0;
    }
  }
  return 1;
}

/* A relative path of plain parts: no empty, "." or ".." parts and no
 * control bytes or backslashes. */
static int safe(const char *path) {
  if (!*path || *path == '/' || strlen(path) > 1024) {
    return 0;
  }
  const char *part = path;
  for (const char *c = path;; c++) {
    if (*c == '/' || !*c) {
      size_t length = (size_t)(c - part);
      if (!length || (length == 1 && part[0] == '.') ||
          (length == 2 && part[0] == '.' && part[1] == '.')) {
        return 0;
      }
      if (!*c) {
        return 1;
      }
      part = c + 1;
    } else if ((unsigned char)*c < 32 || *c == '\\' || *c == 127) {
      return 0;
    }
  }
}

static const char *mime_type(const char *path) {
  static const struct {
    const char *extension, *mime;
  } types[] = {{".png", "image/png"},   {".webp", "image/webp"},
               {".avif", "image/avif"}, {".opus", "audio/ogg"},
               {".ogg", "audio/ogg"},   {".wav", "audio/wav"},
               {".txt", "text/plain"},  {".json", "application/json"}};

  const char *dot = strrchr(path, '.');
  for (size_t i = 0; dot && i < sizeof types / sizeof *types; i++) {
    if (!strcmp(dot, types[i].extension)) {
      return types[i].mime;
    }
  }
  return "application/octet-stream";
}

static unsigned char *read_file(const char *path, size_t limit, size_t *length) {
  char full[4096];
  if (snprintf(full, sizeof full, "%s/%s", zx_app_root, path) >= (int)sizeof full) {
    return NULL;
  }
  FILE *file = fopen(full, "rb");
  if (!file) {
    return NULL;
  }
  unsigned char *bytes = NULL;
  long size = -1;
  if (!fseek(file, 0, SEEK_END) && (size = ftell(file)) > 0 && (size_t)size <= limit &&
      !fseek(file, 0, SEEK_SET)) {
    bytes = malloc((size_t)size + 1);
    if (bytes && fread(bytes, 1, (size_t)size, file) != (size_t)size) {
      free(bytes);
      bytes = NULL;
    }
  }
  fclose(file);
  if (bytes) {
    bytes[size] = 0;
    *length = (size_t)size;
  }
  return bytes;
}

static ZxValue open_asset(Assets *assets, const char *path) {
  ZxRuntime *runtime = assets->runtime;
  const char *mime = mime_type(path);
  if (!mime || !safe(path)) {
    return zx_utf8(runtime, "{\"error\":\"path\"}");
  }
  for (Opened *at = assets->opened; at; at = at->next) {
    if (!strcmp(at->path, path)) {
      char answer[128];
      snprintf(answer, sizeof answer, "{\"resource\":%u,\"mime\":\"%s\"}", at->resource,
               mime);
      return zx_utf8(runtime, answer);
    }
  }
  size_t length = 0;
  unsigned char *bytes = read_file(path, MAX_FILE, &length);
  if (!bytes) {
    return zx_utf8(runtime, "{\"error\":\"missing\"}");
  }
  Opened *opened = calloc(1, sizeof *opened);
  char *copy = strdup(path);
  if (!opened || !copy) {
    free(opened);
    free(copy);
    free(bytes);
    return zx_utf8(runtime, "{\"error\":\"memory\"}");
  }
  opened->path = copy;
  opened->resource = zx_resource_append(runtime, mime, bytes, length);
  opened->next = assets->opened;
  assets->opened = opened;
  char answer[128];
  snprintf(answer, sizeof answer, "{\"resource\":%u,\"mime\":\"%s\"}", opened->resource,
           mime);
  return zx_utf8(runtime, answer);
}

static ZxValue text_asset(ZxRuntime *runtime, const char *path) {
  if (!safe(path) || !mime_type(path) || strncmp(mime_type(path), "text/", 5)) {
    return zx_utf8(runtime, "{\"error\":\"path\"}");
  }
  size_t length = 0;
  unsigned char *bytes = read_file(path, MAX_TEXT, &length);
  if (!bytes) {
    return zx_utf8(runtime, "{\"error\":\"missing\"}");
  }
  ZxValue keys[] = {zx_utf8(runtime, "text")};
  ZxValue values[] = {zx_utf8_bytes(runtime, (const char *)bytes, length)};
  free(bytes);
  ZxValue reply = zx_object(runtime, keys, values, 1);
  return zx_json_stringify(runtime, reply);
}

static ZxValue call(ZxRuntime *runtime, void *state, ZxValue input) {
  Assets *assets = state;
  if (input.type != ZX_STRING || input.heap->length > 4096) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  ZxValue request = field(runtime, zx_json_parse(runtime, input, 1), "value");
  ZxValue op = field(runtime, request, "op");
  ZxValue path_value = field(runtime, request, "path");
  if (path_value.type != ZX_STRING) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  char *path = zx_to_utf8(runtime, path_value);
  ZxValue result = is(op, "open")   ? open_asset(assets, path)
                   : is(op, "text") ? text_asset(runtime, path)
                                    : zx_utf8(runtime, "{\"error\":\"request\"}");
  free(path);
  return result;
}

static void dispose(void *state) {
  Assets *assets = state;
  while (assets->opened) {
    Opened *next = assets->opened->next;
    free(assets->opened->path);
    free(assets->opened);
    assets->opened = next;
  }
  free(assets);
}

void zx_assets_prepare(ZxRuntime *runtime, void *platform) {
  (void)platform;
  Assets *assets = calloc(1, sizeof *assets);
  if (!assets) {
    zx_error("cannot allocate assets state");
  }
  assets->runtime = runtime;
  zx_register_service(runtime, "assets", call, assets, dispose);
}
