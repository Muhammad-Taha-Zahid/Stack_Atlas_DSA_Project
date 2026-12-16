// Logo.jsx - the StackAtlas logo: three stacked layers (the "stack" of an index) with a
// magnifier on top (the search).  Navy-to-blue badge; the same drawing is in public/favicon.svg
// and branding/ (SVG files for reports and slides).

let counter = 0;

export function LogoMark({ size = 30 }) {
  const id = `atlas-g-${(counter = (counter + 1) % 1000)}`;   // gradient ids must be unique on the page
  return (
    <svg className="logo-svg" viewBox="0 0 64 64" width={size} height={size} role="img" aria-label="StackAtlas logo">
      <defs>
        <linearGradient id={id} x1="0" y1="0" x2="1" y2="1">
          <stop offset="0" stopColor="#0B2545" />
          <stop offset="1" stopColor="#1D4ED8" />
        </linearGradient>
      </defs>
      <rect width="64" height="64" rx="16" fill={`url(#${id})`} />
      <path d="M32 9 52 19 32 29 12 19Z" fill="#BFDBFE" />
      <path d="M12 27.5 32 37.5 52 27.5" fill="none" stroke="#93C5FD" strokeWidth="4.5" strokeLinecap="round" strokeLinejoin="round" />
      <path d="M12 36 32 46 52 36" fill="none" stroke="#60A5FA" strokeWidth="4.5" strokeLinecap="round" strokeLinejoin="round" />
      <circle cx="43" cy="42" r="9.5" fill="#1D4ED8" stroke="#fff" strokeWidth="4" />
      <path d="M50 49.5 57 57" stroke="#fff" strokeWidth="5" strokeLinecap="round" />
    </svg>
  );
}

export function Wordmark() {
  return <span className="wordmark"><span className="wm-stack">Stack</span><span className="wm-atlas">Atlas</span></span>;
}
