# Assets

App files opened by path at run time, for apps whose data names thousands of
pictures and sounds (picture books, narration). Paths are relative to the
app's folder:

```ts
import { asset, assetText } from "ziran/assets/assets";

const page = asset("assets/pages/tiger.webp"); // use like an imported file
const index = assetText("assets/speech.txt");
```

`asset` returns a resource that works anywhere an imported file does: `<img
src>`, 3D textures and the audio module. Each file is read once and kept as a
program resource. It returns `undefined` for a missing file or an unsafe
path (absolute paths, empty, `.` or `..` parts, backslashes or control
bytes). `assetText` returns a `.txt` file's UTF-8 text.

For text bundled in the image, use `import words from "./words.txt?resource"`
and call `resourceText(words)` when needed. This decodes up to 16 MiB of UTF-8
from the image without opening a file or URL. It throws for an invalid handle or
wrong media type. Ordinary `.txt` imports remain strings.

A large file makes the program wait while it is read. `assetReady(path)` starts
reading it beside the program and tells whether `asset(path)` can answer at once.
Ask again on a later frame until it returns `true`; a missing file is ready too. In a
browser it is always ready.

Recognized types: PNG, WebP, AVIF, Opus/Ogg, WAV, text and JSON; any other
file opens as `application/octet-stream` bytes for a module that reads them
(vector art, data). Files are up to 64 MiB (16 MiB for text).

The Linux host reads below the entry's folder, which the compiler records in
native builds. An installed application started by `tools/open-app` reads
below its current installed revision instead; `tools/install-app` copies the
app's `assets/` folder there. For standalone Linux packages, place `assets/`
beside the executable and export `ZIRAN_ASSETS_BESIDE_EXECUTABLE=1` in the
launcher. This selects that directory for all asset reads, independently of
the working directory and without registering an installed application.

On Android, pass the directory to stage with
`ZIRAN_ANDROID_ASSETS`. Its contents are read from the APK using the same
relative paths, so `asset("assets/pages/tiger.webp")` reads
`assets/pages/tiger.webp` within the staged directory.

The browser host opens app paths under `assets/` from the deployed `assets/`
directory next to the page. A preview host can set the `ziran-assets-base`
meta element to the URL of that directory. The host reads each requested file
on demand and shares its exact bytes with the program's resource table. Files
outside that directory, including app-local private material, remain outside
the browser asset capability.

For a group of files needed together at startup, declare one
`<link rel="preload" as="fetch" crossorigin data-ziran-assets href="./assets/start.pack">`.
The pack belongs inside the configured assets directory. Its first line is a
UTF-8 JSON array of `[path, byteLength]` pairs followed by LF, then each
file's bytes in order. Use the same `assets/…` paths as `asset()` and
`assetText()`. The host validates the pack before the program starts. Other
files still open individually on demand.

Run `python3 pack.py assets start.pack` to pack a directory. Put the output
outside the input tree, then stage it as `assets/start.pack`. Each file must be
nonempty and at most 64 MiB. The writer rejects links and unsafe names.

For apps that use unpacked image assets exclusively for ZX UI display,
`<meta name="ziran-image-assets" content="deferred">` lets the web renderer
fetch each image asynchronously when it needs dimensions or pixels. Both
operations share one request. Missing files are reported at decode time.
Leave this mode off if the app reads image bytes or passes them to another
service. Packed files, audio and text keep their usual byte access.

For deferred images used together after startup, list their packs in the page.

```html
<script type="application/json" data-ziran-image-packs>
{"./assets/forest.pack":["assets/tree.avif","assets/bird.avif"]}
</script>
```

Use the same binary format as the startup pack. The first request for a member
loads the group once. Unvisited groups stay on disk. Each image path must belong
to a single group, and pack URLs must stay inside the assets directory.
