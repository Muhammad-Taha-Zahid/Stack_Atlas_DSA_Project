// api.js - every call from the browser to our Python API lives here.
// Owner: Member 1 - Muhammad Muthar

async function request(path, options = {}) {
  const response = await fetch(path, options);
  const data = await response.json().catch(() => ({}));
  if (!response.ok) {
    // FastAPI puts error messages in "detail"
    const detail = typeof data.detail === "string" ? data.detail : "Something went wrong";
    throw new Error(detail);
  }
  return data;
}

// allWords = true: only documents that contain every word (the default shows ALL matches,
// documents with every word first).  size = results per page (10 to 100).  site = one site key ("" = all).
export function search(query, page, semantic, allWords = false, size = 10, site = "") {
  const params = new URLSearchParams({ q: query, page, size, semantic, all_words: allWords });
  if (site) params.set("site", site);
  return request(`/api/search?${params}`);
}

export function autocomplete(text, signal) {
  return request(`/api/autocomplete?${new URLSearchParams({ q: text })}`, { signal });
}

export function getDocument(docId) {
  return request(`/api/documents/${docId}`);
}

export function addDocument(doc) {
  return request("/api/documents", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(doc),
  });
}

export function uploadFile(file) {
  const form = new FormData();
  form.append("file", file);
  return request("/api/documents/upload", { method: "POST", body: form });
}

export function getStats() {
  return request("/api/stats");
}

export function mergeNow() {
  return request("/api/merge", { method: "POST" });
}

// Word IDs, barrels and posting-list lengths of a query (for the "How it works" animation).
export function explain(query) {
  return request(`/api/explain?${new URLSearchParams({ q: query })}`);
}
