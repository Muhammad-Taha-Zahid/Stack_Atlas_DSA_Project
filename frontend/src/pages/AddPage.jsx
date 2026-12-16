// AddPage.jsx - "Contribute": add your own documents while the engine is running.
//
// Three ways: compose a thread in the editor, drop .json / .txt / .xml files, or paste JSON.
// A live preview shows how the thread will look in the results.  The server indexes it in a few
// milliseconds, so it is searchable at once.  New threads wait in a small in-memory index and are
// merged into the barrel files in the background (see the status panel).

import { useEffect, useState } from "react";
import { navigate } from "../App.jsx";
import { addDocument, getStats, mergeNow, uploadFile } from "../api.js";
import { siteColor } from "../lib/sites.js";

const JSON_EXAMPLE = `[
  {
    "title": "How do I version a REST API?",
    "tags": ["rest", "api-design"],
    "body": "Should the version go in the URL or a header?",
    "answers": ["Put it in the URL, e.g. /v2/users ..."]
  }
]`;

const MODES = [["write", "Compose"], ["upload", "Upload files"], ["json", "Paste JSON"]];

export default function AddPage() {
  const [mode, setMode] = useState("write");
  const [title, setTitle] = useState("");
  const [tags, setTags] = useState([]);
  const [tagText, setTagText] = useState("");
  const [body, setBody] = useState("");
  const [answer, setAnswer] = useState("");
  const [jsonText, setJsonText] = useState("");
  const [recent, setRecent] = useState([]);
  const [error, setError] = useState(null);
  const [busy, setBusy] = useState(false);
  const [dragging, setDragging] = useState(false);
  const [stats, setStats] = useState(null);
  const [merging, setMerging] = useState(false);

  const refreshStats = () => getStats().then(setStats).catch(() => {});
  useEffect(() => { refreshStats(); }, []);

  function addTag(text) {
    const tag = text.trim().toLowerCase().replace(/\s+/g, "-");
    if (tag && !tags.includes(tag) && tags.length < 8) setTags([...tags, tag]);
    setTagText("");
  }

  const remember = (entries, file) => setRecent((list) => [...entries.map((a) => ({ ...a, file })), ...list].slice(0, 12));

  async function run(task) {
    setError(null);
    setBusy(true);
    try { await task(); } catch (e) { setError(e.message); } finally { setBusy(false); refreshStats(); }
  }

  const submitWrite = (event) => {
    event.preventDefault();
    run(async () => {
      const doc = { title, body, tags };
      if (answer.trim()) doc.answers = [answer.trim()];
      const response = await addDocument(doc);
      remember(response.added);
      setTitle(""); setTags([]); setBody(""); setAnswer("");
    });
  };

  const submitJson = () => run(async () => {
    let parsed;
    try { parsed = JSON.parse(jsonText); } catch { throw new Error("That is not valid JSON."); }
    const response = await addDocument(parsed);
    remember(response.added);
    setJsonText("");
  });

  const upload = (files) => run(async () => {
    for (const file of files) {
      try {
        const response = await uploadFile(file);
        remember(response.added, file.name);
      } catch (e) {
        setError(`${file.name}: ${e.message}`);
      }
    }
  });

  async function merge() {
    setMerging(true);
    try { await mergeNow(); } catch (e) { setError(e.message); }
    setTimeout(() => { refreshStats(); setMerging(false); }, 1200);
  }

  const pending = stats?.pending_in_memory ?? 0;

  return (
    <div className="contribute">
      <header className="page-head">
        <h1>Contribute</h1>
        <p>Add your own threads to the atlas. They are searchable the moment they are indexed.</p>
      </header>

      <div className="contribute-grid">
        <section className="panel">
          <div className="tabs" role="tablist">
            {MODES.map(([key, label]) => (
              <button key={key} role="tab" aria-selected={mode === key} className={mode === key ? "on" : ""}
                      onClick={() => { setMode(key); setError(null); }}>{label}</button>
            ))}
          </div>

          {mode === "write" && (
            <form className="editor" onSubmit={submitWrite}>
              <input className="editor-title" value={title} onChange={(e) => setTitle(e.target.value)}
                     placeholder="Give your question a title" maxLength={300} aria-label="Title" />
              <div className="tag-input">
                {tags.map((t) => (
                  <span key={t} className="chip static">{t}<button type="button" aria-label={`Remove ${t}`}
                        onClick={() => setTags(tags.filter((x) => x !== t))}>×</button></span>
                ))}
                <input value={tagText} onChange={(e) => setTagText(e.target.value)} aria-label="Tags"
                       placeholder={tags.length ? "" : "Add tags: type one and press Enter"}
                       onKeyDown={(e) => {
                         if (e.key === "Enter" || e.key === ",") { e.preventDefault(); addTag(tagText); }
                         else if (e.key === "Backspace" && !tagText && tags.length) setTags(tags.slice(0, -1));
                       }}
                       onBlur={() => tagText && addTag(tagText)} />
              </div>
              <textarea value={body} onChange={(e) => setBody(e.target.value)} rows={7} aria-label="Question"
                        placeholder="Describe the question…" />
              <textarea value={answer} onChange={(e) => setAnswer(e.target.value)} rows={4} aria-label="Answer"
                        placeholder="Optional: an answer" />
              <div className="editor-actions">
                <button className="button" disabled={busy || (!title.trim() && !body.trim())}>
                  {busy ? "Indexing…" : "Add to the atlas"}
                </button>
              </div>
            </form>
          )}

          {mode === "upload" && (
            <div className="editor">
              <label className={`drop ${dragging ? "over" : ""}`}
                     onDragOver={(e) => { e.preventDefault(); setDragging(true); }}
                     onDragLeave={() => setDragging(false)}
                     onDrop={(e) => { e.preventDefault(); setDragging(false); upload([...e.dataTransfer.files]); }}>
                <input type="file" accept=".json,.xml,.txt" multiple hidden onChange={(e) => upload([...e.target.files])} />
                <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 16V5m0 0L7.5 9.5M12 5l4.5 4.5M5 19h14" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" /></svg>
                <b>Drop files here</b>
                <span>.json, .xml or .txt — or click to choose</span>
              </label>
              <ul className="formats">
                <li><b>.txt</b> first line is the title, the rest is the body</li>
                <li><b>.xml</b> rows in the dataset's own Posts.xml format</li>
                <li><b>.json</b> one thread or a list, in our format or the dataset's</li>
              </ul>
            </div>
          )}

          {mode === "json" && (
            <div className="editor">
              <textarea className="mono" value={jsonText} onChange={(e) => setJsonText(e.target.value)} rows={12}
                        placeholder={JSON_EXAMPLE} aria-label="JSON" spellCheck={false} />
              <div className="editor-actions">
                <button className="button" onClick={submitJson} disabled={busy || !jsonText.trim()}>
                  {busy ? "Indexing…" : "Add to the atlas"}
                </button>
              </div>
            </div>
          )}

          {error && <p className="error">{error}</p>}
        </section>

        <aside className="side">
          <section className="panel preview" style={{ "--site": siteColor("user") }}>
            <h3>Preview</h3>
            <article className="hit">
              <header className="hit-head"><span className="site-badge"><i />Added by you</span></header>
              <h4 className="hit-title">{title.trim() || "Your title appears here"}</h4>
              <p className="hit-snippet">{body.trim() ? body.trim().slice(0, 220) : "The first words of your question appear here, with your search words highlighted."}</p>
              <div className="chips">{tags.map((t) => <span key={t} className="chip static">{t}</span>)}</div>
            </article>
          </section>

          <section className="panel status">
            <h3>Index status</h3>
            <dl>
              <dt>Threads in the atlas</dt><dd>{stats ? stats.documents.toLocaleString() : "…"}</dd>
              <dt>Waiting to be merged</dt><dd>{stats ? pending : "…"}</dd>
            </dl>
            <p className="muted small">
              New threads are searchable at once from a small memory index. A background merge writes them into the
              barrel files so searching is never blocked.
            </p>
            <button className="button ghost" onClick={merge} disabled={merging || pending === 0}>
              {merging ? "Merging…" : "Merge now"}
            </button>
          </section>
        </aside>
      </div>

      {recent.length > 0 && (
        <section className="panel recent">
          <h3>Added in this visit</h3>
          <ul>
            {recent.map((a) => (
              <li key={a.doc_id}>
                <div>
                  <b>{a.title}</b>
                  <span className="muted small">
                    {a.file ? ` · ${a.file}` : ""} · {a.words} words · indexed in {a.took_ms} ms
                  </span>
                </div>
                <button className="link-button" onClick={() => navigate("/search", { q: a.title, page: 1, semantic: 0 })}>
                  Find it →
                </button>
              </li>
            ))}
          </ul>
        </section>
      )}
    </div>
  );
}
