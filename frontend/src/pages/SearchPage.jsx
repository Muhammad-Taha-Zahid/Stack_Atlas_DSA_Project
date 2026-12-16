// SearchPage.jsx - the explore page (home with the ten sites) and the results page.
//
// The query, page number and switches are read from the address
// (#/search?q=...&page=...&semantic=...&all=...&size=...&site=...), so every results page has its own link.
//
// Results: by default EVERY document that contains at least one query word is listed - the ones with
// all the words first.  "Every word" shows only the documents that contain every word.
// The "Sites" list shows how many matches each of the ten sites has and narrows the search to one.

import { useCallback, useEffect, useState } from "react";
import { navigate } from "../App.jsx";
import { search } from "../api.js";
import SearchBar from "../components/SearchBar.jsx";
import { LogoMark } from "../components/Logo.jsx";
import ResultCard from "../components/ResultCard.jsx";
import Pagination from "../components/Pagination.jsx";
import DocumentModal from "../components/DocumentModal.jsx";
import Skeleton from "../components/Skeleton.jsx";
import Expansions from "../components/Expansions.jsx";
import EmptyState from "../components/EmptyState.jsx";
import { siteColor, siteName } from "../lib/sites.js";

const SKELETON_DELAY_MS = 150;     // placeholders only appear if the answer takes longer than this
const PAGE_SIZES = [10, 25, 50, 100];
const EXAMPLES = ["binary search tree", "git merge vs rebase", "photosynthesis", "sourdough starter", "stoicism"];

export default function SearchPage({ params }) {
  const query = params.get("q") || "";
  const page = Number(params.get("page") || 1);
  const semantic = params.get("semantic") === "1";
  const allWords = params.get("all") === "1";
  const site = params.get("site") || "";
  const bySite = params.get("bysite") === "1";        // "View by site" switched on
  const size = PAGE_SIZES.includes(Number(params.get("size"))) ? Number(params.get("size")) : 10;

  const [data, setData] = useState(null);
  const [showPanel, setShowPanel] = useState(true);   // the side panel can be closed
  const [loading, setLoading] = useState(false);
  const [slow, setSlow] = useState(false);          // true when the search has taken > 150 ms
  const [error, setError] = useState(null);
  const [openId, setOpenId] = useState(null);
  const closeReader = useCallback(() => setOpenId(null), []);

  useEffect(() => {
    if (!query) {
      setData(null);
      return;
    }
    let cancelled = false;
    setLoading(true);
    setSlow(false);
    setError(null);
    const slowTimer = setTimeout(() => setSlow(true), SKELETON_DELAY_MS);
    const started = performance.now();
    search(query, page, semantic, allWords, size, site)
      .then((result) => { if (!cancelled) setData({ ...result, roundTrip: performance.now() - started }); })
      .catch((e) => { if (!cancelled) setError(e.message); })
      .finally(() => {
        clearTimeout(slowTimer);
        if (!cancelled) { setLoading(false); setSlow(false); }
      });
    window.scrollTo(0, 0);
    return () => { cancelled = true; clearTimeout(slowTimer); };
  }, [query, page, semantic, allWords, size, site]);

  // Change one thing and keep the rest of the settings.
  const go = (q, p = 1, changes = {}) => {
    const next = { semantic, allWords, size, site, bySite, ...changes };
    const address = { q, page: p, semantic: next.semantic ? 1 : 0 };
    if (next.allWords) address.all = 1;
    if (next.size !== 10) address.size = next.size;
    if (next.site) address.site = next.site;
    if (next.bySite) address.bysite = 1;
    navigate("/search", address);
  };

  // ---------------------------------------------------------------- home
  if (!query) {
    return (
      <div className="home">
        <div className="home-hero">
          <h1 className="home-title">
            <LogoMark size={68} />
            <span className="wordmark big"><span className="wm-stack">Stack</span><span className="wm-atlas">Atlas</span></span>
          </h1>
          <p className="home-subtitle">Search questions and answers from ten Stack Exchange sites</p>
          <SearchBar large semantic={semantic} onSemanticChange={(s) => navigate("/", s ? { semantic: 1 } : null)}
                     onSearch={(q) => go(q)} />
          <div className="examples">
            Try:{" "}
            {EXAMPLES.map((e) => <button key={e} className="example" onClick={() => go(e)}>{e}</button>)}
          </div>
        </div>
      </div>
    );
  }

  // ---------------------------------------------------------------- results
  const terms = data?.highlight || [];
  const partial = data?.partial_matches ?? 0;
  const multiWord = data ? data.used_query.split(" ").filter(Boolean).length > 1 : false;
  const siteCounts = data?.sites || [];
  const allCount = siteCounts.reduce((sum, s) => sum + s.count, 0);

  return (
    <div className="results-page">
      <SearchBar initialQuery={query} semantic={semantic}
                 onSemanticChange={(s) => go(query, 1, { semantic: s })} onSearch={(q) => go(q)} />

      <div className="toolbar">
        <button className={`toggle ${showPanel ? "on" : ""}`} aria-pressed={showPanel}
                onClick={() => setShowPanel(!showPanel)}>
          {showPanel ? "Hide filters" : "Show filters"}
        </button>
        <button className={`toggle ${bySite ? "on" : ""}`} aria-pressed={bySite}
                onClick={() => { if (!bySite) setShowPanel(true); go(query, 1, { bySite: !bySite, site: bySite ? "" : site }); }}
                title="List the results by site (Computer Science, Biology, ...)">
          View by site
        </button>
      </div>

      <div className={`results-layout ${showPanel ? "" : "no-panel"}`}>
        {showPanel && (
          <aside className="filters" aria-label="Filters">
            {bySite && (
              <section>
                <h4>Sites</h4>
                <ul className="site-list">
                  <li>
                    <button className={!site ? "on" : ""} onClick={() => go(query, 1, { site: "" })}>
                      <span>All sites</span><b>{data ? allCount.toLocaleString() : ""}</b>
                    </button>
                  </li>
                  {siteCounts.map((s) => (
                    <li key={s.key}>
                      <button className={site === s.key ? "on" : ""} style={{ "--site": siteColor(s.key) }}
                              onClick={() => go(query, 1, { site: s.key })}>
                        <span><i />{siteName(s.key, s.name)}</span><b>{s.count.toLocaleString()}</b>
                      </button>
                    </li>
                  ))}
                </ul>
              </section>
            )}
            <section>
              <h4>Show</h4>
              <div className="segmented" role="group" aria-label="Which documents to show">
                <button className={!allWords ? "on" : ""} aria-pressed={!allWords}
                        onClick={() => go(query, 1, { allWords: false })}
                        title="Every document with at least one of your words (all-word matches first)">All results</button>
                <button className={allWords ? "on" : ""} aria-pressed={allWords}
                        onClick={() => go(query, 1, { allWords: true })}
                        title="Only documents that contain every word">Every word</button>
              </div>
            </section>
            <section>
              <h4>Results per page</h4>
              <div className="segmented" role="group" aria-label="Results per page">
                {PAGE_SIZES.map((n) => (
                  <button key={n} className={size === n ? "on" : ""} aria-pressed={size === n}
                          onClick={() => go(query, 1, { size: n })}>{n}</button>
                ))}
              </div>
            </section>
          </aside>
        )}

        <div className={loading ? "results loading" : "results"}>
          {error && <p className="error">Could not search: {error}</p>}

          {data && (
            <>
              <p className="summary" aria-live="polite">
                {data.total === 0 ? "No results" : <><b>{data.total.toLocaleString()}</b> results</>}
                {site && <> in <b>{siteName(site)}</b></>}
                {multiWord && data.full_matches > 0 && partial > 0 &&
                  <> — {data.full_matches.toLocaleString()} with every word, {partial.toLocaleString()} with some</>}
                <span className="timing"> · {data.took_ms} ms on the server · {Math.round(data.roundTrip)} ms in total</span>
              </p>

              {data.corrected && (
                <p className="notice">
                  Showing results for{" "}
                  <button className="link-button strong" onClick={() => go(data.used_query)}>{data.used_query}</button>
                  {" "}— no document contains <s>{query}</s>.
                </p>
              )}
              {data.missing_words.length > 0 && (
                <p className="notice">Not found anywhere: {data.missing_words.map((w) => <s key={w}>{w} </s>)}</p>
              )}
              {semantic && Object.keys(data.expansions).length > 0 && (
                <Expansions key={`${data.used_query}-${data.page}`} expansions={data.expansions} />
              )}
              {semantic && data.total > 0 && Object.keys(data.expansions).length === 0 && (
                <p className="notice muted">No similar words found for this query (or word vectors are not installed).</p>
              )}

              {loading && slow ? <Skeleton /> : data.results.map((result) => (
                <ResultCard key={`${data.page}-${result.doc_id}`} result={result}
                            onOpen={setOpenId} onTag={(tag) => go(tag)} />
              ))}

              {data.total === 0 && (
                <div className="empty">
                  <EmptyState />
                  <p>No documents match <b>{query}</b>{site ? <> in {siteName(site)}</> : null}.</p>
                  <p className="muted">
                    Check the spelling, use fewer words{semantic ? "" : ", or turn on semantic search"}
                    {site ? <>, or <button className="link-button" onClick={() => go(query, 1, { site: "" })}>search all sites</button></> : null}.
                  </p>
                </div>
              )}

              <Pagination page={data.page} pages={data.pages} onPage={(p) => go(query, p)} />
            </>
          )}
          {!data && loading && slow && <Skeleton />}
        </div>
      </div>
      {loading && <p className="sr-only" role="status">Searching…</p>}
      {openId !== null && <DocumentModal docId={openId} terms={terms} onClose={closeReader} />}
    </div>
  );
}
