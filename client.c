#include <stddef.h>
#include <string.h>
#include <ziran_value.h>

#define ZX_ASSET_MAX_PATH 1024

static zx_value field(zx_value value, const char *name) {
  return zxv_get(value, zxv_string(name));
}

static int result_container(zx_value value) {
  return zxv_is_array(value) ||
         (!zxv_equal(value, zxv_null()) && !zxv_is_array(value) &&
          zxv_equal(zxv_typeof(value), zxv_string("object")));
}

static zx_value request(zx_value transport, zx_value path, const char *operation) {
  int embedded = !strcmp(operation, "resourceText");
  if (embedded ? !zxv_is_number(path) : !zxv_is_string(path)) {
    return zxv_undefined();
  }

  zx_value body = zxv_object();
  zxv_set(body, zxv_string("op"), zxv_string(operation));
  zxv_set(body, zxv_string(embedded ? "resource" : "path"), path);

  zx_value reply = zxv_call1(transport, zxv_json_stringify(body));
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }

  zx_value parsed = zxv_json_parse_safe(reply);
  zx_value result = field(parsed, "value");
  return result_container(result) && zxv_equal(field(result, "error"), zxv_undefined())
             ? result
             : zxv_undefined();
}

static unsigned unit(zx_value path, double index) {
  return (unsigned)zxv_char_code(path, index);
}

static double encoded_length(zx_value path) {
  double length = zxv_length(path), bytes = 0;
  for (double at = 0; at < length; at++) {
    unsigned code = unit(path, at);
    if (code >= 0xd800 && code < 0xdc00 && at + 1 < length &&
        unit(path, at + 1) >= 0xdc00 && unit(path, at + 1) < 0xe000) {
      bytes += 4;
      at++;
    } else if (code >= 0xd800 && code < 0xe000) {
      bytes += 3;
    } else if (code < 0x80) {
      bytes += 1;
    } else if (code < 0x800) {
      bytes += 2;
    } else {
      bytes += 3;
    }
  }
  return bytes;
}

static int valid_path(zx_value path) {
  if (!zxv_is_string(path)) {
    return 0;
  }

  double length = zxv_length(path);
  if (length == 0 || length > ZX_ASSET_MAX_PATH ||
      encoded_length(path) > ZX_ASSET_MAX_PATH || unit(path, 0) == '/') {
    return 0;
  }

  double part = 0;
  for (double at = 0; at <= length; at++) {
    unsigned code = at == length ? '/' : unit(path, at);
    if (code != '/') {
      if (code < 32 || code == '\\' || code == 127) {
        return 0;
      }
      continue;
    }

    double size = at - part;
    if (size == 0 || (size == 1 && unit(path, part) == '.') ||
        (size == 2 && unit(path, part) == '.' && unit(path, part + 1) == '.')) {
      return 0;
    }
    part = at + 1;
  }
  return 1;
}

static int suffix(zx_value path, double dot, const char *extension) {
  double length = zxv_length(path), size = strlen(extension);
  if (length - dot != size) {
    return 0;
  }
  for (size_t at = 0; at < (size_t)size; at++) {
    if (unit(path, dot + (double)at) != (unsigned)extension[at]) {
      return 0;
    }
  }
  return 1;
}

static const char *mime_for(zx_value path) {
  double dot = -1;
  for (double at = 0; at < zxv_length(path); at++) {
    if (unit(path, at) == '.') {
      dot = at;
    }
  }
  if (dot < 0) {
    return "application/octet-stream";
  }
  if (suffix(path, dot, ".png")) {
    return "image/png";
  }
  if (suffix(path, dot, ".webp")) {
    return "image/webp";
  }
  if (suffix(path, dot, ".avif")) {
    return "image/avif";
  }
  if (suffix(path, dot, ".opus") || suffix(path, dot, ".ogg")) {
    return "audio/ogg";
  }
  if (suffix(path, dot, ".wav")) {
    return "audio/wav";
  }
  if (suffix(path, dot, ".txt")) {
    return "text/plain";
  }
  if (suffix(path, dot, ".json")) {
    return "application/json";
  }
  return "application/octet-stream";
}

zx_value zx_assets_asset(zx_value transport, zx_value path) {
  zx_value result = request(transport, path, "open");
  if (zxv_equal(result, zxv_undefined())) {
    return result;
  }

  zx_value resource = field(result, "resource"), mime = field(result, "mime");
  if (!zxv_is_number(resource) || !zxv_is_string(mime)) {
    return zxv_undefined();
  }

  zx_value value = zxv_object();
  zxv_set(value, zxv_string("__ziranResource"), resource);
  zxv_set(value, zxv_string("mime"), mime);
  return value;
}

zx_value zx_assets_asset_text(zx_value transport, zx_value path) {
  zx_value result = request(transport, path, "text");
  if (zxv_equal(result, zxv_undefined())) {
    return result;
  }

  zx_value text = field(result, "text");
  return zxv_is_string(text) ? text : zxv_undefined();
}

zx_value zx_assets_ready(zx_value transport, zx_value path) {
  zx_value result = request(transport, path, "ready");
  return zxv_boolean(zxv_equal(result, zxv_undefined()) ||
                     !zxv_equal(field(result, "ready"), zxv_boolean(0)));
}

zx_value zx_assets_path_mime(zx_value path) {
  if (!valid_path(path)) {
    return zxv_undefined();
  }
  return zxv_string(mime_for(path));
}

zx_value zx_assets_resource_text(zx_value transport, zx_value resource) {
  zx_value result =
      request(transport, field(resource, "__ziranResource"), "resourceText");
  if (!zxv_equal(result, zxv_undefined())) {
    zx_value text = field(result, "text");
    if (zxv_is_string(text)) {
      return text;
    }
  }
  zxv_throw(zxv_string("Cannot read embedded UTF-8 text"));
  return zxv_undefined();
}
