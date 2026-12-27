/**
 * @file
 * Writes a compressed copy of each file beside it, name.gz and name.br, for servers that send them:
 *
 *   node tools/web/compress.mjs FILE...
 */
import { readFile, writeFile } from "node:fs/promises";
import { promisify } from "node:util";
import zlib from "node:zlib";

const gzip = promisify(zlib.gzip);
const brotli = promisify(zlib.brotliCompress);

await Promise.all(process.argv.slice(2).map(async (file) => {
	const data = await readFile(file);
	const params = {
		[zlib.constants.BROTLI_PARAM_QUALITY]: zlib.constants.BROTLI_MAX_QUALITY,
		[zlib.constants.BROTLI_PARAM_LGWIN]: zlib.constants.BROTLI_MAX_WINDOW_BITS,
		[zlib.constants.BROTLI_PARAM_SIZE_HINT]: data.length,
	};
	await writeFile(file + ".gz", await gzip(data, { level: 9 }));
	await writeFile(file + ".br", await brotli(data, { params }));
}));
