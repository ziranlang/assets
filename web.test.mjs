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

function deferredGroups(index) {
  globalThis.document = {
    baseURI: "https://dejungle.si/books/",
    querySelector(selector) {
      if (selector.includes("ziran-image-assets")) {
        return {};
      }
      if (selector.includes("data-ziran-image-packs")) {
        return { textContent: JSON.stringify(index) };
      }
      return null;
    }
  };
  const resources = [];
  const service = prepare({ portable: () => () => "image/avif" }, resources);
  const call = (op, path) => JSON.parse(service.call(JSON.stringify({ op, path })));
  return { service, call, image: (path) => resources[call("open", path).resource] };
}

test("only the requested image group loads, once across ready and concurrent decodes", async () => {
  const names = ["assets/a.avif", "assets/b.avif", "assets/c.avif"];
  const { service, call, image } = deferredGroups({
    "./assets/first.pack": names,
    "./assets/second.pack": ["assets/d.avif"]
  });
  let reads = 0;
  globalThis.fetch = async (url) => {
    reads++;
    assert.equal(url.href, "https://dejungle.si/books/assets/first.pack");
    return new Response(JSON.stringify(names.map((name) => [name, 2])) + "\naabbcc");
  };
  await service.start();
  const [a, b] = names.slice(0, 2).map(image);
  assert.equal(reads, 0);
  assert.equal(call("ready", names[2]).ready, false);
  const blobs = await Promise.all([a.imageBlob(), b.imageBlob(), a.imageBlob()]);
  assert.deepEqual(await Promise.all(blobs.map((blob) => blob.text())), [
    "aa",
    "bb",
    "aa"
  ]);
  assert.equal(blobs[0], blobs[2]);
  assert.equal(blobs[0].type, "image/avif");
  assert.equal(call("ready", names[2]).ready, true);
  assert.equal(new TextDecoder().decode(image(names[2]).bytes), "cc");
  assert.equal(reads, 1);
  service.dispose();
});

test("deferred packs reject foreign paths, duplicates and incomplete content", async () => {
  const file = "assets/a.avif";
  assert.throws(() => deferredGroups({ "../outside.pack": [file] }), /location/);
  assert.throws(() => deferredGroups({ "./assets/p.pack": [file, file] }), /duplicate/);
  for (const body of [
    '[["assets/a.avif",2]]\na',
    '[["assets/a.avif",2]]\naab',
    "[]\n"
  ]) {
    const { service, image } = deferredGroups({ "./assets/p.pack": [file] });
    globalThis.fetch = async () => new Response(body);
    await assert.rejects(image(file).imageBlob(), /asset pack|packed image/);
    service.dispose();
  }
});

test("resource text uses only the referenced UTF-8 bytes in the image", () => {
  globalThis.document = { baseURI: "https://example.org/", querySelector: () => null };
  const bytes = new TextEncoder().encode("\uFEFFسلام 🌍\0");
  const service = prepare({}, [
    { mime: "text/plain", bytes },
    { mime: "image/png", bytes }
  ]);
  const read = (resource) =>
    JSON.parse(service.call(JSON.stringify({ op: "resourceText", resource })));
  assert.deepEqual(read(0), { text: "\uFEFFسلام 🌍\0" });
  for (const id of [1, -1, 0.5, "0", null, 2]) {
    assert.equal(read(id).error, "request");
  }
  service.dispose();
});
