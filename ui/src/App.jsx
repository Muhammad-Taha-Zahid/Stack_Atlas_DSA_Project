import { useEffect, useRef, useState } from "react";
import { search, suggest, addDocuments } from "./api.js";

const PAGE = 10;
const EXAMPLES = ["quicksort", "binary search tree", "bread flour yeast"];

function SearchBox({ initial, onSubmit }) {
  const [text, setText] = useState(initial);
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
    clearTimeout(timer.current);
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
        clearTimeout(timer.current);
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
        placeholder="Search questions and answers"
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
    const began = performance.now();
    search(query, PAGE, page * PAGE)
      .then((d) => !stale && setData({ ...d, ms: Math.round(performance.now() - began) }))
      .catch((e) => !stale && (setError(e.message), setData(null)))
      .finally(() => !stale && setLoading(false));
    return () => (stale = true);
  }, [query, page]);

  if (error) return <p role="alert" className="error">{error}</p>;
  if (!data) return <p className="meta" aria-live="polite">{loading ? "Searching..." : ""}</p>;

  const pages = Math.max(1, Math.ceil(data.total / PAGE));
  const similar = [...new Set(Object.values(data.expansions || {}).flat())];

  return (
    <section aria-live="polite">
      <p className="meta">
        {data.total} result{data.total === 1 ? "" : "s"} ({data.ms} ms)
      </p>
      {similar.length > 0 && <p className="meta">Also searched for: {similar.join(", ")}</p>}
      <ol className="results">
        {data.results.map((r) => (
          <li key={r.docID}>
            <p className="site">{r.site}</p>
            <h2>{r.title}</h2>
            <p className="snippet">{r.snippet}</p>
            <p className="facts">
              {r.hasAccepted && <span className="accepted">✓ Accepted answer</span>}
              <span>Score {r.score}</span>
              <span>{r.answerCount} answers</span>
              <span>{r.viewCount?.toLocaleString()} views</span>
              <span>{r.creationDate?.slice(0, 10)}</span>
            </p>
            <p>
              {(r.tags || []).map((t) => (
                <span className="tag" key={t}>{t}</span>
              ))}
            </p>
          </li>
        ))}
      </ol>
      {data.total === 0 && <p>No results. Try fewer words or a different spelling.</p>}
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
  const [file, setFile] = useState(null);
  const [from, setFrom] = useState("form");

  const set = (k) => (e) => setForm({ ...form, [k]: e.target.value });

  async function send(docs) {
    setBad(false);
    setMsg("Adding...");
    try {
      await addDocuments(docs);
      setBad(false);
      setMsg("✓ Content added successfully (" + docs.length + " document" + (docs.length === 1 ? "" : "s") + "). You can search for it now.");
      return true;
    } catch (e) {
      setBad(true);
      setMsg(e.message);
    }
  }

  async function submit(e) {
    e.preventDefault();
    setFrom("form");
    const added = await send([{ ...form, tags: form.tags.split(",").map((t) => t.trim()).filter(Boolean) }]);
    if (added) setForm({ title: "", site: "", tags: "", body: "" });
  }

  async function upload(e) {
    e.preventDefault();
    const formElement = e.target;
    setFrom("file");
    if (!file) return;
    const text = await file.text();
    if (file.name.endsWith(".json")) {
      try {
        const parsed = JSON.parse(text);
        if (await send(Array.isArray(parsed) ? parsed : [parsed])) reset(formElement);
      } catch {
        setBad(true);
        setMsg("This file is not valid JSON.");
      }
    } else {
      if (await send([{ title: file.name, site: "uploaded", tags: [], body: text }])) reset(formElement);
    }
  }

  const status = (where) =>
    msg && from === where && <p role={bad ? "alert" : "status"} className={bad ? "error" : "ok"}>{msg}</p>;

  function reset(formElement) {
    formElement.reset();
    setFile(null);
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
      {status("form")}
      <h2>Or upload a file</h2>
      <form onSubmit={upload} className="form">
        <label className="file">JSON or plain text file<input type="file" accept=".json,.txt" onChange={(e) => { setFile(e.target.files[0] || null); setMsg(""); }} /></label>
        <button type="submit" disabled={!file}>Upload file</button>
      </form>
      {status("file")}
    </section>
  );
}

export default function App() {
  const [page, setPage] = useState("search");
  const [query, setQuery] = useState("");
  const home = page === "search" && !query;

  function goHome() {
    setPage("search");
    setQuery("");
  }

  return (
    <div className={home ? "app home" : "app"}>
      <a href="#main" className="skip">Skip to content</a>
      <header>
        <button className="logo" onClick={goHome}>Stack<span>Atlas</span></button>
        <nav aria-label="Main">
          <button className={page === "search" ? "tab on" : "tab"} onClick={() => setPage("search")}>Search</button>
          <button className={page === "add" ? "tab on" : "tab"} onClick={() => setPage("add")}>Add content</button>
        </nav>
      </header>
      <main id="main">
        {page === "search" ? (
          <>
            {home && <h1 className="brand">Stack<span>Atlas</span></h1>}
            <SearchBox key={query} initial={query} onSubmit={setQuery} />
            {home ? (
              <p className="examples">
                Try
                {EXAMPLES.map((q) => (
                  <button key={q} onClick={() => setQuery(q)}>{q}</button>
                ))}
              </p>
            ) : (
              <Results query={query} />
            )}
          </>
        ) : (
          <AddContent />
        )}
      </main>
      <footer>CS-250 DSA project, NUST SEECS. Muhammad Asadullah, Uswa Fatima, Muhammad Taha Zahid</footer>
    </div>
  );
}
