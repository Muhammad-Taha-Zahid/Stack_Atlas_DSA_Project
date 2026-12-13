import { useEffect, useRef, useState } from "react";
import { search, suggest, addDocuments } from "./api.js";

const PAGE = 10;

function SearchBox({ onSubmit }) {
  const [text, setText] = useState("");
  const [items, setItems] = useState([]);
  const [open, setOpen] = useState(false);
  const [active, setActive] = useState(-1);
  const timer = useRef(null);

  function onChange(e) {
    const v = e.target.value;
    setText(v);
    setActive(-1);
    clearTimeout(timer.current);
    if (!v.trim()) {
      setItems([]);
      setOpen(false);
      return;
    }
    timer.current = setTimeout(async () => {
      const found = await suggest(v.trim());
      setItems(found);
      setOpen(found.length > 0);
    }, 20);  // suggestions must show within 100 ms of a keystroke
  }

  function choose(word) {
    setText(word);
    setOpen(false);
    onSubmit(word);
  }

  function onKeyDown(e) {
    if (e.key === "ArrowDown") {
      e.preventDefault();
      setActive((a) => Math.min(a + 1, items.length - 1));
    } else if (e.key === "ArrowUp") {
      e.preventDefault();
      setActive((a) => Math.max(a - 1, -1));
    } else if (e.key === "Escape") {
      setOpen(false);
    } else if (e.key === "Enter" && open && active >= 0) {
      e.preventDefault();
      choose(items[active]);
    }
  }

  return (
    <form
      role="search"
      className="searchbox"
      onSubmit={(e) => {
        e.preventDefault();
        setOpen(false);
        if (text.trim()) onSubmit(text.trim());
      }}
    >
      <label htmlFor="q" className="sr-only">Search Stack Exchange threads</label>
      <input
        id="q"
        type="search"
        value={text}
        onChange={onChange}
        onKeyDown={onKeyDown}
        placeholder="Search, for example: binary search tree"
        autoComplete="off"
        role="combobox"
        aria-expanded={open}
        aria-controls="suggestions"
        aria-autocomplete="list"
        aria-activedescendant={active >= 0 ? "sg-" + active : undefined}
      />
      <button type="submit">Search</button>
      {open && (
        <ul id="suggestions" role="listbox" className="suggestions">
          {items.map((w, i) => (
            <li
              key={w}
              id={"sg-" + i}
              role="option"
              aria-selected={i === active}
              className={i === active ? "on" : ""}
              onMouseDown={() => choose(w)}
            >
              {w}
            </li>
          ))}
        </ul>
      )}
    </form>
  );
}

function Results({ query }) {
  const [page, setPage] = useState(0);
  const [data, setData] = useState(null);
  const [error, setError] = useState("");
  const [loading, setLoading] = useState(false);

  useEffect(() => setPage(0), [query]);

  useEffect(() => {
    if (!query) return;
    let stale = false;
    setLoading(true);
    setError("");
    search(query, PAGE, page * PAGE)
      .then((d) => !stale && setData(d))
      .catch((e) => !stale && (setError(e.message), setData(null)))
      .finally(() => !stale && setLoading(false));
    return () => (stale = true);
  }, [query, page]);

  if (!query) return <p className="hint">Type a query to search the threads.</p>;
  if (error) return <p role="alert" className="error">{error}</p>;
  if (!data) return <p aria-live="polite">{loading ? "Searching..." : ""}</p>;

  const pages = Math.max(1, Math.ceil(data.total / PAGE));
  const s = data.stats;

  return (
    <section aria-live="polite">
      <p className="meta">
        {data.total} result{data.total === 1 ? "" : "s"} for "{data.query}"
        {s && ` · ${s.barrelsOpened} barrel files opened, ${s.bytesRead} bytes read`}
      </p>
      <ol className="results" start={page * PAGE + 1}>
        {data.results.map((r) => (
          <li key={r.docID}>
            <h2>{r.title}</h2>
            <p className="site">{r.site}</p>
            <p>
              {(r.tags || []).map((t) => (
                <span className="tag" key={t}>{t}</span>
              ))}
            </p>
            {r.matchedFields && <p className="meta">Matched in: {r.matchedFields.join(", ")}</p>}
          </li>
        ))}
      </ol>
      {data.total === 0 && <p className="hint">No documents contain all the words.</p>}
      {pages > 1 && (
        <nav className="pager" aria-label="Pagination">
          <button disabled={page === 0} onClick={() => setPage(page - 1)}>Previous</button>
          <span>Page {page + 1} of {pages}</span>
          <button disabled={page + 1 >= pages} onClick={() => setPage(page + 1)}>Next</button>
        </nav>
      )}
    </section>
  );
}

function AddContent() {
  const [form, setForm] = useState({ title: "", site: "", tags: "", body: "" });
  const [msg, setMsg] = useState("");
  const [bad, setBad] = useState(false);

  const set = (k) => (e) => setForm({ ...form, [k]: e.target.value });

  async function send(docs) {
    try {
      await addDocuments(docs);
      setBad(false);
      setMsg(docs.length + " document(s) sent. They will appear in search after the merge.");
    } catch (e) {
      setBad(true);
      setMsg(e.message);
    }
  }

  function submit(e) {
    e.preventDefault();
    send([{ ...form, tags: form.tags.split(",").map((t) => t.trim()).filter(Boolean) }]);
  }

  async function upload(e) {
    const file = e.target.files[0];
    if (!file) return;
    const text = await file.text();
    if (file.name.endsWith(".json")) {
      try {
        const parsed = JSON.parse(text);
        send(Array.isArray(parsed) ? parsed : [parsed]);
      } catch {
        setBad(true);
        setMsg("This file is not valid JSON.");
      }
    } else {
      send([{ title: file.name, site: "uploaded", tags: [], body: text }]);
    }
  }

  return (
    <section>
      <h1>Add content</h1>
      <form onSubmit={submit} className="form">
        <label>Title<input required value={form.title} onChange={set("title")} /></label>
        <label>Site<input value={form.site} onChange={set("site")} placeholder="for example cs.stackexchange.com" /></label>
        <label>Tags (comma separated)<input value={form.tags} onChange={set("tags")} /></label>
        <label>Text<textarea required rows="6" value={form.body} onChange={set("body")} /></label>
        <button type="submit">Add document</button>
      </form>
      <h2>Or upload a file</h2>
      <label className="file">JSON or plain text file<input type="file" accept=".json,.txt" onChange={upload} /></label>
      {msg && <p role={bad ? "alert" : "status"} className={bad ? "error" : "ok"}>{msg}</p>}
    </section>
  );
}

export default function App() {
  const [page, setPage] = useState("search");
  const [query, setQuery] = useState("");

  return (
    <>
      <a href="#main" className="skip">Skip to content</a>
      <header>
        <div className="bar">
          <strong className="logo">StackAtlas</strong>
          <nav aria-label="Main">
            <button className={page === "search" ? "tab on" : "tab"} onClick={() => setPage("search")}>Search</button>
            <button className={page === "add" ? "tab on" : "tab"} onClick={() => setPage("add")}>Add content</button>
          </nav>
        </div>
      </header>
      <main id="main">
        {page === "search" ? (
          <>
            <SearchBox onSubmit={setQuery} />
            <Results query={query} />
          </>
        ) : (
          <AddContent />
        )}
      </main>
      <footer>CS-250 DSA project · NUST SEECS · Muhammad Asadullah, Uswa Fatima, Muhammad Taha Zahid</footer>
    </>
  );
}