type Transport = (request: string) => string | undefined;

export function zx_assets_asset(transport: Transport, path: string): unknown;

export function zx_assets_asset_text(transport: Transport, path: string): unknown;

export function zx_assets_path_mime(path: string): string | undefined;
