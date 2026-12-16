// ResultCard.jsx - one search result, shown as a row of the result list.
//
// The server sends text as small pieces: [{text: "...", hit: true/false}].
// Pieces with hit = true are query words and are shown highlighted.  Web addresses inside the
// snippet are clickable (see RichText.jsx).  A coloured edge and badge show the site.

import { Highlighted } from "./RichText.jsx";
import { siteColor } from "../lib/sites.js";

export { Highlighted };

function formatNumber(n) {
  if (n >= 1_000_000) return `${(n / 1_000_000).toFixed(1)}M`;
  if (n >= 1_000) return `${(n / 1_000).toFixed(n >= 10_000 ? 0 : 1)}k`;
  return String(n);
}

export default function ResultCard({ result, onOpen, onTag }) {
  const fromUser = result.source === "user";
  const host = result.url ? result.url.replace(/^https?:\/\//, "").split("/")[0] : "";
  return (
    <article className={`hit ${result.matched_all ? "" : "partial"}`} style={{ "--site": siteColor(result.site) }}>
      <header className="hit-head">
        <span className="site-badge"><i />{result.site_name}</span>
        {!fromUser && <span className="crumb">{host} › questions › {result.url.split("/").pop()}</span>}
        {!result.matched_all && <span className="hint" title="Contains some, not all, of your words">partial match</span>}
      </header>

      <h3 className="hit-title">
        {fromUser ? (
          <button className="link-button" onClick={() => onOpen(result.doc_id)}>
            <Highlighted segments={result.title_segments} />
          </button>
        ) : (
          <a href={result.url} target="_blank" rel="noopener noreferrer">
            <Highlighted segments={result.title_segments} />
          </a>
        )}
      </h3>

      <p className="hit-snippet"><Highlighted segments={result.snippet} links /></p>

      <footer className="hit-foot">
        <div className="chips">
          {result.tags.slice(0, 6).map((tag) => (
            <button key={tag} className="chip" onClick={() => onTag(tag)}>{tag}</button>
          ))}
        </div>
        <div className="facts">
          <span title="Votes">▲ {result.votes}</span>
          <span title="Views">{formatNumber(result.views)} views</span>
          <span className={result.accepted ? "ok" : ""}>
            {result.accepted ? "✓ " : ""}{result.answer_count} {result.answer_count === 1 ? "answer" : "answers"}
          </span>
          {result.created && <span>{result.created}</span>}
          <button className="read-here" onClick={() => onOpen(result.doc_id)}>Read here</button>
        </div>
      </footer>

      <p className="credit">
        {fromUser ? result.license : (
          <>
            {result.owner_url ? <a href={result.owner_url} target="_blank" rel="noopener noreferrer">user {result.owner}</a>
              : result.owner || "anonymous"}{" "}
            · {result.license} · relevance {result.relevance}
          </>
        )}
      </p>
    </article>
  );
}
