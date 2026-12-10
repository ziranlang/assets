# Assets source review

Internal source review dated 2026-12-10 at `e065138`.

The typed client passes a relative path to the configured asset service and checks
the returned text or resource fields. The Linux provider constrains path components,
supported MIME types and individual file sizes. It caches opened resources by path
in the runtime.

Local checks covered UTF-8 filenames, BOM, NUL, caching and Lua on Linux, nine
browser protocol cases, and a typed client build for both Android ARM ABIs.

## Open findings

### ASSETS-1 Asset reads rely on the trust of the application directory

Medium severity. `native.c`, `client.c`.

The provider checks the path lexically and opens it using fopen. Access through
filesystem links therefore depends on the application directory layout and
ownership.

Use an application asset tree maintained by the trusted host.

### ASSETS-2 The cache retains opened resources for the runtime lifetime

Low severity. `native.c`.

The provider limits each file and reuses a resource for repeated requests to the
same path. Distinct assets accumulate in the runtime resource table.

Account for the total asset set in the embedding resource budget.

## Scope limits

The review covers the client and Linux provider. Resource decoding by image, font
and audio consumers is separate.

[Native service source](https://git.waozi.xyz/ziran/assets/src/commit/e065138e1d43b60a5293a1fd1f0ef96b77a3e833/native.c)
[Typed client source](https://git.waozi.xyz/ziran/assets/src/commit/e065138e1d43b60a5293a1fd1f0ef96b77a3e833/client.c)
