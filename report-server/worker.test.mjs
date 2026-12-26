// node --test report-server/
import assert from "node:assert/strict";
import { afterEach, beforeEach, test } from "node:test";
import * as module from "./worker.js";

const worker = module.default;
// as in worker.js
const MAX_BYTES = 2_000_000, MAX_A_DAY = 50;

const real = globalThis.fetch;
let calls, today, puts, allowed, keys;
const env = {
  REPO: "someone/reports",
  GITHUB_TOKEN: "secret-token",
  PER_ADDRESS: { limit: async ({ key }) => (keys.push(key), { success: allowed }) },
};
beforeEach(() => {
  calls = []; today = 0; puts = [201]; allowed = true; keys = [];
  globalThis.fetch = async (url, init = {}) => {
    calls.push({ url, ...init });
    if (init.method === "PUT") return new Response("{}", { status: puts.shift() });
    if (today === "down") return new Response("{}", { status: 500 });
    return today ? Response.json(Array(today).fill({})) : new Response("{}", { status: 404 });
  };
});
afterEach(() => { globalThis.fetch = real; });

const report = "MII" + "A".repeat(997);
const post = (body, headers = {}) =>
  worker.fetch(new Request("https://x/report", { method: "POST", body, headers: { "cf-connecting-ip": "192.0.2.1", ...headers } }), env);

test("a report is stored as it came", async () => {
  const r = await post(report);
  assert.equal(r.status, 201);
  const { id } = await r.json();
  assert.match(id, /^\d{8}-[0-9a-f]{8}$/);
  const put = calls.at(-1);
  assert.match(put.url, new RegExp(`^https://api.github.com/repos/someone/reports/contents/reports/\\d{4}-\\d\\d-\\d\\d/${id}\\.cms$`));
  assert.deepEqual(JSON.parse(put.body), { message: id, content: report });
  assert.equal(put.headers.authorization, "Bearer secret-token");
  assert.deepEqual(keys, ["192.0.2.1"]);
});

test("what is not a report is refused, and nothing is asked of GitHub", async () => {
  for (const bad of ["", "MII", "hello ".repeat(100), report + '","branch":"x', report + "\n", "X" + report, "=" + report])
    assert.equal((await post(bad)).status, 400, bad.slice(-20));
  assert.equal((await post("M".repeat(MAX_BYTES + 1))).status, 413);
  assert.equal((await worker.fetch(new Request("https://x/report"), env)).status, 405);
  assert.equal((await worker.fetch(new Request("https://x/"), env)).status, 404);
  assert.equal(calls.length, 0);
});

test("nothing but the handler is exported: Cloudflare refuses to start otherwise", () => {
  assert.deepEqual(Object.keys(module), ["default"]);
});

test("limits: one address, one day", async () => {
  allowed = false;
  assert.equal((await post(report)).status, 429);
  assert.equal(calls.length, 0);
  allowed = true;
  today = MAX_A_DAY;
  assert.equal((await post(report)).status, 429);
  today = MAX_A_DAY - 1;
  assert.equal((await post(report)).status, 201);
});

test("GitHub's trouble: tried again after a conflict, never told in detail", async () => {
  puts = [409, 201];
  assert.equal((await post(report)).status, 201);
  puts = [401];
  const r = await post(report);
  assert.equal(r.status, 502);
  assert.ok(!(await r.text()).includes("secret"));
  today = "down";
  assert.equal((await post(report)).status, 502);
});
