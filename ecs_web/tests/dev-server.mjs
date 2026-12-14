import { createServer } from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import { resolve, sep } from 'node:path';

const root = resolve(import.meta.dirname, '..');
const types = { '.html': 'text/html', '.css': 'text/css', '.mjs': 'text/javascript', '.json': 'application/json', '.jsonl': 'application/x-ndjson', '.bin': 'application/octet-stream' };
createServer(async (request, response) => {
  try {
    const path = decodeURIComponent(new URL(request.url, 'http://127.0.0.1').pathname);
    const file = resolve(root, `.${path === '/' ? '/index.html' : path}`);
    if (!file.startsWith(root + sep)) throw new Error('Invalid path');
    const stats = await stat(file);
    if (!stats.isFile()) throw new Error('Not a file');
    const suffix = file.slice(file.lastIndexOf('.'));
    response.writeHead(200, { 'Content-Type': `${types[suffix] ?? 'application/octet-stream'}; charset=utf-8` });
    response.end(await readFile(file));
  } catch {
    response.writeHead(404).end('Not found');
  }
}).listen(8081, '127.0.0.1', () => console.log('http://127.0.0.1:8081/'));
