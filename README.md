# Assets

App files opened by path at run time, for apps whose data names thousands of
pictures and sounds (picture books, narration). Paths are relative to the
app's folder:

```ts
import { asset, assetText } from "../../modules/assets/assets";

const page = asset("assets/pages/tiger.webp"); // use like an imported file
const index = assetText("assets/speech.txt");
```

`asset` returns a resource that works anywhere an imported file does: `<img
src>`, 3D textures and the audio module. Each file is read once and kept as a
program resource. It returns `undefined` for a missing file or an unsafe
path (absolute paths, empty, `.` or `..` parts, backslashes or control
bytes). `assetText` returns a `.txt` file's UTF-8 text.

Recognized types: PNG, WebP, AVIF, Opus/Ogg, WAV, text and JSON; any other
file opens as `application/octet-stream` bytes for a module that reads them
(vector art, data). Files are up to 64 MiB (16 MiB for text).

On Linux the native `assets` service reads below the entry's folder, which the
Ziran compiler records in native builds. Packaged installs, the browser and
Android are not implemented yet.
