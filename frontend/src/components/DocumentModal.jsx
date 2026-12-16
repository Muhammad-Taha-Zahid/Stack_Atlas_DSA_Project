// DocumentModal.jsx - the reader: a panel that slides in from the right with the whole thread.
//
// `terms` are the words of the search: they are highlighted in the whole text, and every web
// address in the question or answers is a clickable link.

import { useEffect, useState } from "react";
import { getDocument } from "../api.js";
import { RichText } from "./RichText.jsx";
import { siteColor } from "../lib/sites.js";

export default function DocumentModal({ docId, terms = [], onClose }) {
  const [doc, setDoc] = useState(null);
  const [error, setError] = useState(null);

  useEffect(() => {
    getDocument(docId).then(setDoc).catch((e) => setError(e.message));
    const onKey = (e) => e.key === "Escape" && onClose();
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [docId, onClose]);

  return (
    <div className="drawer-backdrop" onClick={onClose}>
      <aside className="drawer" onClick={(e) => e.stopPropagation()} role="dialog" aria-modal="true"
             style={{ "--site": siteColor(doc?.site || "user") }}>
        <button className="drawer-close" onClick={onClose} aria-label="Close">×</button>
        {error && <p className="error">{error}</p>}
        {!doc && !error && <p className="muted">Loading…</p>}
        {doc && (
          <>
            <span className="site-badge"><i />{doc.site_name}</span>
            <h2><RichText text={doc.title} terms={terms} /></h2>
            <div className="chips">{doc.tags.map((t) => <span key={t} className="chip static">{t}</span>)}</div>
            <p className="thread-text"><RichText text={doc.body} terms={terms} /></p>
            {doc.answers.length > 0 && <h4>{doc.answers.length} {doc.answers.length === 1 ? "answer" : "answers"} shown</h4>}
            {doc.answers.map((answer, i) => (
              <div key={i} className={`answer ${i === 0 && doc.accepted ? "accepted" : ""}`}>
                {i === 0 && doc.accepted && <div className="accepted-label">✓ Accepted answer</div>}
                <RichText text={answer} terms={terms} />
              </div>
            ))}
            <p className="credit">{doc.license}</p>
            {doc.url && (
              <a className="button" href={doc.url} target="_blank" rel="noopener noreferrer">
                Open the original ↗
              </a>
            )}
          </>
        )}
      </aside>
    </div>
  );
}
