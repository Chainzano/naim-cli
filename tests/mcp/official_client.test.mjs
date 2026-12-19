// official_client_tests.py starts the controller and gives the setup.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Client, StreamableHTTPClientTransport } from '@modelcontextprotocol/client';
import { StdioClientTransport } from '@modelcontextprotocol/client/stdio';

const setup = JSON.parse(process.env.NAIM_MCP_TEST);
const endpoint = `${setup.address}/mcp`;

// Over HTTP the client has its key in a header. Over stdio it starts naim-cli.
const transports = {
  http: (key) => new StreamableHTTPClientTransport(new URL(endpoint), {
    requestInit: { headers: { Authorization: `Bearer ${key}` } },
  }),
  stdio: (key) => new StdioClientTransport({
    command: setup.cli, args: ['--controller', setup.address, 'mcp', 'serve', '--stdio'],
    env: { NAIM_CONTROLLER_BEARER_TOKEN: key },
  }),
};

async function connect(context, transport, mode, key) {
  const client = new Client({ name: 'naim-test', version: '1' }, { versionNegotiation: { mode } });
  context.after(() => client.close().catch(() => {}));
  await client.connect(transports[transport](key));
  return client;
}
const read = (client, operation) =>
  client.callTool({ name: 'naim_read', arguments: { operation, arguments: {} } });

// "legacy" starts with initialize. "auto" selects the revision without a handshake.
for (const [mode, version] of [['legacy', '2025-11-25'], ['auto', '2026-07-28']]) {
  for (const transport of Object.keys(transports)) {
    test(`${mode} clients use the tools over ${transport}`, async (context) => {
      const [manager, reader] = await Promise.all([setup.manager, setup.reader].map((key) =>
        connect(context, transport, mode, key)));
      assert.equal(manager.getNegotiatedProtocolVersion(), version);
      assert.equal(manager.getServerVersion().name, 'naim');
      const list = await manager.listTools();
      assert.deepEqual(list.tools.map((item) => item.name).sort(),
        ['naim_apply', 'naim_describe', 'naim_discover', 'naim_read']);
      assert.ok(JSON.stringify(list).length < 8000, 'tool discovery is not compact');

      // Each client has the permissions of its own key.
      const [allowed, denied] = await Promise.all([manager, reader].map((client) =>
        read(client, 'planes.list')));
      assert.equal(allowed.isError, false);
      assert.equal(allowed.structuredContent.status_code, 200);
      assert.deepEqual(JSON.parse(allowed.content[0].text), allowed.structuredContent);
      assert.equal(denied.isError, true);
      assert.equal(denied.structuredContent.code, 'operation_forbidden');

      const change = { name: 'naim_apply', arguments: {
        operation: 'skills.create', request_id: `${mode}-${transport}`,
        arguments: { body: { name: `Test ${mode} ${transport}` } },
      } };
      const changed = await manager.callTool(change);
      assert.equal(changed.isError, false, JSON.stringify(changed));
      assert.equal(changed.structuredContent.operation, 'skills.create');
      // The same request_id does not make a second change.
      assert.deepEqual((await manager.callTool(change)).structuredContent,
        changed.structuredContent);

      const wrong = await manager.callTool({ name: 'naim_read', arguments: { unknown: 1 } });
      assert.equal(wrong.isError, true);
      await assert.rejects(() => manager.callTool({ name: 'unknown', arguments: {} }));
    });
  }
}

test('a revoked key stops its clients, and the other clients go on', async (context) => {
  const manager = await connect(context, 'http', 'legacy', setup.manager);
  const local = await connect(context, 'stdio', 'legacy', setup.manager);
  const reader = await connect(context, 'http', 'legacy', setup.reader);
  const revoked = await fetch(`${setup.address}/api/v1/mcp/keys/${setup.managerId}/revoke`, {
    method: 'POST', body: '{}',
    headers: { cookie: setup.session, origin: setup.address, 'content-type': 'application/json' },
  });
  assert.equal(revoked.status, 200, await revoked.text());
  await assert.rejects(() => manager.listTools());
  await assert.rejects(() => read(local, 'planes.list'), /refused the access key/);
  assert.equal((await reader.listTools()).tools.length, 4);
});

test('the endpoint refuses requests without a key, foreign pages and queries', async () => {
  const post = (url, headers = {}) => fetch(url, { method: 'POST', headers });
  const authorization = `Bearer ${setup.reader}`;
  assert.equal((await post(endpoint)).status, 401);
  assert.equal((await post(endpoint, { authorization, origin: 'https://untrusted.invalid' })).status, 403);
  assert.equal((await post(`${endpoint}?key=a`, { authorization })).status, 404);
});
