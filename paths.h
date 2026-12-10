#ifndef ZIRAN_ASSETS_PATHS_H
#define ZIRAN_ASSETS_PATHS_H

#include "zx/runtime.h"

#include <string.h>

#define ZX_ASSET_MAX_PATH 1024
#define ZX_ASSET_MAX_FILE ((size_t)64 << 20)
#define ZX_ASSET_MAX_TEXT ((size_t)16 << 20)

static inline int zx_asset_path(const char *path) {
  if (!*path || *path == '/' || strlen(path) > ZX_ASSET_MAX_PATH) {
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

static inline int zx_asset_path_value(ZxValue value) {
  if (value.type != ZX_STRING || !value.heap->length ||
      value.heap->length > ZX_ASSET_MAX_PATH) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] == 0) {
      return 0;
    }
  }
  return 1;
}

static inline const char *zx_asset_mime(const char *path) {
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

#endif
