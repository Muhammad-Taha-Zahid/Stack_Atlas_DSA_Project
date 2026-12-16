// Expansions.jsx - "night → evening morning ..." : the similar words semantic search added.
// Each chip pops out of its original word along a thin connector line (see styles.css).

export default function Expansions({ expansions }) {
  return (
    <div className="expansions">
      <span className="muted">Also searched for similar words:</span>
      {Object.entries(expansions).map(([word, similar]) => (
        <span key={word} className="expansion">
          <b>{word}</b>
          <span className="connector" aria-hidden="true" />
          <span className="sr-only"> → </span>
          {similar.map(([w, score], k) => (
            <span key={w} className="similar" style={{ "--k": k }} title={`cosine similarity ${score}`}>{w}</span>
          ))}
        </span>
      ))}
    </div>
  );
}
