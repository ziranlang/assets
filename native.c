/*
 * Load app files from the native host and add them to the program's
 * resources so decoders and audio can use them like imported files.
 */
#include "services.h"
#include "../json/host.h"
#include "paths.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/asset_manager_jni.h>
#include "android.h"
#else
#include <unistd.h>

/* Written into native builds by the Ziran compiler: the entry's folder. */
extern const char zx_app_root[];
#endif

typedef struct Opened {
  char *path;
  uint32_t resource;
  struct Opened *next;
} Opened;

/* A file read beside the program. Its thread owns the bytes until DONE is set. */
typedef struct Read {
  struct Assets *assets;
  char *path;
  unsigned char *bytes;
  size_t length;
  pthread_t thread;
  int done;
  struct Read *next;
} Read;

typedef struct Assets {
  ZxRuntime *runtime;
  Opened *opened;
  Read *reads;
#ifdef __ANDROID__
  JavaVM *vm;
  jobject android_assets;
  AAssetManager *manager;
#else
  char root[4096];
#endif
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

static unsigned char *read_file(Assets *assets, const char *path, size_t limit,
                                size_t *length) {
#ifdef __ANDROID__
  AAsset *file = assets->manager
                     ? AAssetManager_open(assets->manager, path, AASSET_MODE_STREAMING)
                     : NULL;
  if (!file) {
    return NULL;
  }
  off_t size = AAsset_getLength(file);
  unsigned char *bytes =
      size > 0 && (size_t)size <= limit ? malloc((size_t)size + 1) : NULL;
  if (bytes) {
    for (size_t offset = 0; offset < (size_t)size;) {
      int count = AAsset_read(file, bytes + offset, (size_t)size - offset);
      if (count <= 0) {
        free(bytes);
        bytes = NULL;
        break;
      }
      offset += (size_t)count;
    }
  }
  AAsset_close(file);
#else
  char full[4096 + ZX_ASSET_MAX_PATH + 2];
  if (snprintf(full, sizeof full, "%s/%s", assets->root, path) >= (int)sizeof full) {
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
#endif
  if (bytes) {
    bytes[size] = 0;
    *length = (size_t)size;
  }
  return bytes;
}

static void *read_run(void *payload) {
  Read *read = payload;
  read->bytes = read_file(read->assets, read->path, ZX_ASSET_MAX_FILE, &read->length);
  __atomic_store_n(&read->done, 1, __ATOMIC_RELEASE);
  return NULL;
}

static void read_free(Read *read) {
  free(read->path);
  free(read->bytes);
  free(read);
}

static Read *read_start(Assets *assets, const char *path) {
  Read *read = calloc(1, sizeof *read);
  if (!read) {
    return NULL;
  }
  read->assets = assets;
  read->path = strdup(path);
  if (!read->path || pthread_create(&read->thread, NULL, read_run, read)) {
    read_free(read);
    return NULL;
  }
  read->next = assets->reads;
  assets->reads = read;
  return read;
}

/* Starts reading a file beside the program. The answer is ready once opening it no
 * longer waits for the file, also when no thread can take it. */
static ZxValue ready_asset(Assets *assets, const char *path) {
  int ready = 0;
  for (Opened *at = assets->opened; at && !ready; at = at->next) {
    ready = !strcmp(at->path, path);
  }
  if (!ready) {
    Read *read = assets->reads;
    while (read && strcmp(read->path, path)) {
      read = read->next;
    }
    if (!read) {
      read = read_start(assets, path);
    }
    ready = !read || __atomic_load_n(&read->done, __ATOMIC_ACQUIRE);
  }
  return zx_utf8(assets->runtime, ready ? "{\"ready\":true}" : "{\"ready\":false}");
}

/* The bytes of a file, from its thread when it was asked about before. */
static unsigned char *asset_bytes(Assets *assets, const char *path, size_t *length) {
  for (Read **at = &assets->reads; *at; at = &(*at)->next) {
    Read *read = *at;
    if (strcmp(read->path, path)) {
      continue;
    }
    pthread_join(read->thread, NULL);
    unsigned char *bytes = read->bytes;
    *length = read->length;
    read->bytes = NULL;
    *at = read->next;
    read_free(read);
    return bytes;
  }
  return read_file(assets, path, ZX_ASSET_MAX_FILE, length);
}

static ZxValue open_asset(Assets *assets, const char *path) {
  ZxRuntime *runtime = assets->runtime;
  const char *mime = zx_asset_mime(path);
  for (Opened *at = assets->opened; at; at = at->next) {
    if (!strcmp(at->path, path)) {
      char answer[128];
      snprintf(answer, sizeof answer, "{\"resource\":%u,\"mime\":\"%s\"}", at->resource,
               mime);
      return zx_utf8(runtime, answer);
    }
  }
  size_t length = 0;
  unsigned char *bytes = asset_bytes(assets, path, &length);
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

/* Replies are raw JSON data. A value with no RFC 8259 form is a defect in
 * this provider: fail with its name instead of dropping it. */
static ZxValue assets_wire(ZxRuntime *r, ZxValue data) {
  ZiranJsonHostResult written = ziran_json_host_write(r, data);
  if (written.error) {
    zx_error("assets JSON data: %s", written.error);
  }
  return written.value;
}

static ZxValue text_asset(Assets *assets, const char *path) {
  ZxRuntime *runtime = assets->runtime;
  if (strcmp(zx_asset_mime(path), "text/plain")) {
    return zx_utf8(runtime, "{\"error\":\"path\"}");
  }
  size_t length = 0;
  unsigned char *bytes = read_file(assets, path, ZX_ASSET_MAX_TEXT, &length);
  if (!bytes) {
    return zx_utf8(runtime, "{\"error\":\"missing\"}");
  }
  ZxValue keys[] = {zx_utf8(runtime, "text")};
  ZxValue values[] = {zx_utf8_bytes(runtime, (const char *)bytes, length)};
  free(bytes);
  ZxValue reply = zx_object(runtime, keys, values, 1);
  return assets_wire(runtime, reply);
}

static ZxValue call(ZxRuntime *runtime, void *state, ZxValue input) {
  Assets *assets = state;
  if (input.type != ZX_STRING || input.heap->length > 4096) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  ZxValue request = ziran_json_host_read(runtime, input).value;
  ZxValue op = field(runtime, request, "op");
  if (is(op, "resourceText")) {
    ZxValue id = field(runtime, request, "resource");
    if (id.type != ZX_NUMBER ||
        !(id.number >= 0 && id.number < runtime->program.resource_count) ||
        id.number != (uint32_t)id.number) {
      return zx_utf8(runtime, "{\"error\":\"request\"}");
    }
    const ZxResource *resource = &runtime->program.resources[(uint32_t)id.number];
    if (strcmp(resource->mime, "text/plain") || resource->length > ZX_ASSET_MAX_TEXT) {
      return zx_utf8(runtime, "{\"error\":\"request\"}");
    }
    ZxValue key = zx_utf8(runtime, "text");
    ZxValue value =
        zx_utf8_bytes(runtime, (const char *)resource->bytes, resource->length);
    return assets_wire(runtime, zx_object(runtime, &key, &value, 1));
  }
  ZxValue path_value = field(runtime, request, "path");
  if (!zx_asset_path_value(path_value)) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  char *path = zx_to_utf8(runtime, path_value);
  if (!zx_asset_path(path)) {
    free(path);
    return zx_utf8(runtime, "{\"error\":\"path\"}");
  }
  ZxValue result = is(op, "open")    ? open_asset(assets, path)
                   : is(op, "ready") ? ready_asset(assets, path)
                   : is(op, "text")  ? text_asset(assets, path)
                                     : zx_utf8(runtime, "{\"error\":\"request\"}");
  free(path);
  return result;
}

static void dispose(void *state) {
  Assets *assets = state;
  while (assets->reads) {
    Read *next = assets->reads->next;
    pthread_join(assets->reads->thread, NULL);
    read_free(assets->reads);
    assets->reads = next;
  }
  while (assets->opened) {
    Opened *next = assets->opened->next;
    free(assets->opened->path);
    free(assets->opened);
    assets->opened = next;
  }
#ifdef __ANDROID__
  if (assets->android_assets) {
    JavaVM *vm = assets->vm;
    JNIEnv *env = NULL;
    int attached = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_EDETACHED;
    if (attached) {
      (*vm)->AttachCurrentThread(vm, &env, NULL);
    }
    if (env) {
      (*env)->DeleteGlobalRef(env, assets->android_assets);
      if (attached) {
        (*vm)->DetachCurrentThread(vm);
      }
    }
  }
#endif
  free(assets);
}

#ifdef __ANDROID__
static void prepare_android(Assets *assets, ZxAndroidContext *context) {
  JNIEnv *env = context ? context->env : NULL;
  if (!env || !context->application || (*env)->GetJavaVM(env, &assets->vm) != JNI_OK) {
    return;
  }
  jclass type = (*env)->GetObjectClass(env, context->application);
  jmethodID get_assets =
      type ? (*env)->GetMethodID(env, type, "getAssets",
                                 "()Landroid/content/res/AssetManager;")
           : NULL;
  jobject manager =
      get_assets ? (*env)->CallObjectMethod(env, context->application, get_assets)
                 : NULL;
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
  } else if (manager) {
    assets->android_assets = (*env)->NewGlobalRef(env, manager);
    if (assets->android_assets) {
      assets->manager = AAssetManager_fromJava(env, assets->android_assets);
    }
  }
  (*env)->DeleteLocalRef(env, manager);
  (*env)->DeleteLocalRef(env, type);
}
#else
/* tools/open-app starts an installed application with ZIRAN_INSTALLED_APP
   set, and the runtime accepts only the verified UI of its current revision.
   Standalone packages can explicitly use the same layout without claiming
   a registered application identity. Development builds use the entry root. */
static void prepare_root(Assets *assets) {
  const char *root = zx_app_root;
  char program[sizeof assets->root];
  const char *beside = getenv("ZIRAN_ASSETS_BESIDE_EXECUTABLE");
  if (getenv("ZIRAN_INSTALLED_APP") || (beside && !strcmp(beside, "1"))) {
    ssize_t length = readlink("/proc/self/exe", program, sizeof program - 1);
    if (length <= 0 || length >= (ssize_t)sizeof program - 1) {
      zx_error("assets: cannot locate the installed application");
    }
    program[length] = 0;
    char *slash = strrchr(program, '/');
    if (!slash || slash == program) {
      zx_error("assets: cannot locate the installed application");
    }
    *slash = 0;
    root = program;
  }
  if (snprintf(assets->root, sizeof assets->root, "%s", root) >=
      (int)sizeof assets->root) {
    zx_error("assets: the application folder path is too long");
  }
}
#endif

void zx_assets_prepare(ZxRuntime *runtime, void *platform) {
  Assets *assets = calloc(1, sizeof *assets);
  if (!assets) {
    zx_error("cannot allocate assets state");
  }
  assets->runtime = runtime;
#ifdef __ANDROID__
  prepare_android(assets, platform);
#else
  (void)platform;
  prepare_root(assets);
#endif
  zx_register_service(runtime, "assets", call, assets, dispose);
}
