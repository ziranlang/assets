// node --experimental-strip-types --test web.test.mjs
import assert from "node:assert/strict";
import test from "node:test";
import { prepare } from "./web.ts";

test("deferred image measurement and decoding share one asynchronous read", async () => {
  globalThis.document = {
    baseURI: "https://dejungle.si/books/",
    querySelector: (selector) => (selector.includes("ziran-image-assets") ? {} : null)
  };
  let reads = 0;
  globalThis.fetch = async (url) => {
    reads++;
    assert.equal(url.href, "https://dejungle.si/books/assets/cover.avif");
    return {
      status: 200,
      url: url.href,
      headers: new Headers(),
      blob: async () => new Blob(["abc"])
    };
  };
  const resources = [];
  const service = prepare({ portable: () => () => "image/avif" }, resources);
  const open = () =>
    JSON.parse(service.call('{"op":"open","path":"assets/cover.avif"}'));
  assert.equal(open().resource, 0);
  assert.equal(open().resource, 0);
  assert.equal(reads, 0);
  const [size, pixels] = await Promise.all([
    resources[0].imageBlob(),
    resources[0].imageBlob()
  ]);
  assert.equal(size, pixels);
  assert.equal(pixels.type, "image/avif");
  assert.equal(reads, 1);
  service.dispose();
});
