const BASE = import.meta.env.VITE_API_URL || "http://127.0.0.1:8000";

async function get(path) {
  const res = await fetch(BASE + path);
  if (!res.ok) throw new Error((await res.json().catch(() => ({}))).detail || res.statusText);
  return res.json();
}

export const search = (q, limit, offset) =>
  get(`/search?q=${encodeURIComponent(q)}&limit=${limit}&offset=${offset}`);

export const getDoc = (id) => get(`/doc/${id}`);

// Uswa's endpoint: GET /suggest?q=abc -> { suggestions: [...] }
// until it exists, a few dummy words keep the dropdown working
const DUMMY = ["algorithm", "array", "binary search", "binary tree", "bread", "graph", "hash table", "quicksort"];
export async function suggest(q) {
  try {
    return (await get(`/suggest?q=${encodeURIComponent(q)}`)).suggestions;
  } catch {
    return DUMMY.filter((w) => w.startsWith(q.toLowerCase())).slice(0, 5);
  }
}

// Taha's endpoint: POST /add with a JSON list of documents
export async function addDocuments(docs) {
  const res = await fetch(BASE + "/add", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ documents: docs }),
  });
  if (!res.ok) throw new Error("Server could not add the content (" + res.status + ")");
  return res.json();
}