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

test("ready starts one read and settles for both available and missing files", async () => {
  globalThis.document = {
    baseURI: "https://dejungle.si/books/",
    querySelector: () => null
  };
  let reads = 0;
  globalThis.fetch = async (url) => {
    reads++;
    return {
      status: url.pathname.endsWith("missing.txt") ? 404 : 200,
      url: url.href,
      headers: new Headers(),
      arrayBuffer: async () => new TextEncoder().encode("hello").buffer
    };
  };
  const service = prepare({ portable: () => () => "text/plain" }, []);
  for (const file of ["speech", "missing"]) {
    const call = (op) =>
      JSON.parse(service.call(JSON.stringify({ op, path: `assets/${file}.txt` })));
    assert.equal(call("ready").ready, false);
    assert.equal(call("ready").ready, false);
    await new Promise(setImmediate);
    assert.equal(call("ready").ready, true);
    assert.deepEqual(
      call("text"),
      file === "speech" ? { text: "hello" } : { error: "missing" }
    );
  }
  assert.equal(reads, 2);
  service.dispose();
});
