import { print } from "ziran";
import { resourceText } from "./assets";
import resource from "./resource.test.txt?resource";

if (resourceText(resource) !== "Café 日本語 🌱\n") {
  throw "lost text";
}
let rejected = false;
try {
  resourceText({ __ziranResource: -1, mime: "text/plain" });
} catch {
  rejected = true;
}
if (!rejected) {
  throw "accepted invalid handle";
}
print("embedded text passed");
