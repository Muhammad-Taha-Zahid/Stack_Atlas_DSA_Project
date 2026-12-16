// Skeleton.jsx - grey shimmering placeholder cards, shown only when a search is slow (> 150 ms).

export default function Skeleton({ count = 4 }) {
  return (
    <div className="skeletons" aria-hidden="true">
      {Array.from({ length: count }, (_, i) => (
        <div key={i} className="skeleton">
          <span className="sk-line sk-short" />
          <span className="sk-line sk-title" />
          <span className="sk-line" />
          <span className="sk-line sk-medium" />
        </div>
      ))}
    </div>
  );
}
