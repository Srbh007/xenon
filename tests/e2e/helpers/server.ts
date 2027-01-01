// Purpose: the local web server of the tests. "/login" is a sign-in form; "/who" shows which test
// profile opened it (each profile stores its own name in localStorage).
import * as http from 'node:http';
import type { AddressInfo } from 'node:net';

const LOGIN = `<!doctype html><title>login</title>
<form method="post" action="/done">
<input id="user" name="username" autocomplete="username" aria-label="User name">
<input id="pass" name="password" type="password" autocomplete="current-password" aria-label="Password">
<button>Sign in</button></form>`;

const WHO = `<!doctype html><title>who</title><p id="who"></p><script>
const mark = new URLSearchParams(location.search).get('mark');
if (mark) localStorage.setItem('who', mark);
document.getElementById('who').textContent = localStorage.getItem('who') || 'nobody';
</script>`;

export interface TestServer {
  url(host: string, path: string): string;
  close(): Promise<void>;
}

export async function startServer(): Promise<TestServer> {
  const server = http.createServer((req, res) => {
    const route = (req.url ?? '/').split('?')[0];
    res.setHeader('content-type', 'text/html; charset=utf-8');
    if (route === '/login') return void res.end(LOGIN);
    if (route === '/who') return void res.end(WHO);
    req.resume();
    res.end('<!doctype html><title>done</title><p>Signed in</p>');
  });
  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', resolve));
  const { port } = server.address() as AddressInfo;
  return {
    url: (host, path) => `http://${host}:${port}${path}`,
    close: () => new Promise<void>((resolve) => { server.closeAllConnections(); server.close(() => resolve()); }),
  };
}
