// Where the app sends problem reports (Settings > About > "Report a
// problem"): a Cloudflare Worker that puts each one, as it comes, in a
// private repository on GitHub. It can't read them: they are encrypted for
// the project's key (src/report/seal.h). Setting it up: README.md.
//
//   POST /report   the report: CMS, DER in base64, one line
//   201 {"id": "20261226-1a2b3c4d"}
//
// The free plan gives 10 ms of CPU for a request, so the text goes on to
// GitHub as it came (its API takes base64), never decoded.

// (not exported: Cloudflare takes only handlers for a module's exports)
const MAX_BYTES = 2_000_000;
const MAX_A_DAY = 50;

const answer = (status, body) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { "content-type": "application/json", "cache-control": "no-store" },
  });

const github = (env, path, init = {}) =>
  fetch(`${env.GITHUB_API ?? "https://api.github.com"}/repos/${env.REPO}/contents/${path}`, {
    ...init,
    headers: {
      accept: "application/vnd.github+json",
      authorization: `Bearer ${env.GITHUB_TOKEN}`,
      "user-agent": "kmessaging-reports",
      "x-github-api-version": "2022-11-28",
    },
  });

// how many came on this day; null when GitHub doesn't say
async function countOf(env, day) {
  const r = await github(env, `reports/${day}`);
  if (r.status === 404) return 0;
  if (!r.ok) return null;
  return (await r.json()).length;
}

export default {
  async fetch(request, env) {
    if (new URL(request.url).pathname !== "/report") return answer(404, { error: "not found" });
    if (request.method !== "POST") return answer(405, { error: "POST only" });
    // (the length is checked again below: this one is only what is claimed)
    if (Number(request.headers.get("content-length") ?? 0) > MAX_BYTES) return answer(413, { error: "too large" });

    // a few a minute from one address; not kept anywhere
    const ip = request.headers.get("cf-connecting-ip") ?? "?";
    if (!(await env.PER_ADDRESS.limit({ key: ip })).success) return answer(429, { error: "too many" });

    const body = await request.text();
    if (body.length > MAX_BYTES) return answer(413, { error: "too large" });
    // DER's first byte, 0x30, is "M" in base64; the rest only base64, so it
    // can stand in the JSON below as it is
    if (body.length < 400 || body[0] !== "M" || !/^[A-Za-z0-9+/]+={0,2}$/.test(body))
      return answer(400, { error: "not a report" });

    const day = new Date().toISOString().slice(0, 10);
    const count = await countOf(env, day);
    if (count === null) return answer(502, { error: "storage" });
    if (count >= MAX_A_DAY) return answer(429, { error: "too many" });

    const random = crypto.getRandomValues(new Uint8Array(4));
    const id = `${day.replaceAll("-", "")}-${[...random].map((b) => b.toString(16).padStart(2, "0")).join("")}`;
    const json = `{"message":"${id}","content":"${body}"}`;
    // (409: another one was being written at the same moment)
    for (let left = 3; left > 0; left--) {
      const r = await github(env, `reports/${day}/${id}.cms`, { method: "PUT", body: json });
      if (r.status === 201) return answer(201, { id });
      if (r.status !== 409) break;
    }
    return answer(502, { error: "storage" });
  },
};
