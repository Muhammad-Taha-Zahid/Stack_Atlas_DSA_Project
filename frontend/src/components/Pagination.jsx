// Pagination.jsx - "‹ 1 2 3 … 40 ›" under the results.  Every page of the result list can be reached:
// the first and last page are always shown, with a window of pages around the current one.
// Owner: Member 1 - Muhammad Muthar

export default function Pagination({ page, pages, onPage }) {
  if (pages <= 1) return null;
  const wanted = new Set([1, pages]);
  for (let p = page - 3; p <= page + 3; p++) if (p >= 1 && p <= pages) wanted.add(p);
  const shown = [...wanted].sort((a, b) => a - b);

  const items = [];
  shown.forEach((p, i) => {
    if (i > 0 && p - shown[i - 1] > 1) items.push(<span key={`gap-${p}`} className="page-gap" aria-hidden="true">…</span>);
    items.push(
      <button key={p} className={p === page ? "current" : ""} aria-current={p === page ? "page" : undefined}
              onClick={() => onPage(p)}>{p}</button>
    );
  });

  return (
    <nav className="pagination" aria-label="Pages">
      <button disabled={page === 1} onClick={() => onPage(page - 1)}>‹ Previous</button>
      {items}
      <button disabled={page === pages} onClick={() => onPage(page + 1)}>Next ›</button>
    </nav>
  );
}
