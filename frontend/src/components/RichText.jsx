// RichText.jsx - shows text with the search words highlighted and web addresses clickable.
//
// Two ways in:
//   <Highlighted segments=[{text, hit}, ...] links />   the server already marked the hits (result snippets)
//   <RichText text="..." terms={["git", "rebase"]} />   we mark the hits here (the full document pop-up)
// Web addresses (http://..., https://..., www....) become real links that open in a new tab.

const URL_RE = /(https?:\/\/[^\s<>"'`]+|www\.[^\s<>"'`]+)/g;
const TRAILING_PUNCTUATION = /[.,;:!?)\]}>]+$/;

// Split text into [{url: true, text}, {url: false, text}] pieces.
function splitUrls(text) {
  const pieces = [];
  let last = 0;
  for (const match of text.matchAll(URL_RE)) {
    let url = match[0];
    const trailing = url.match(TRAILING_PUNCTUATION);      // "see https://x.org." -> the dot is not part of the link
    if (trailing) url = url.slice(0, -trailing[0].length);
    if (url.length < 8) continue;
    if (match.index > last) pieces.push({ url: false, text: text.slice(last, match.index) });
    pieces.push({ url: true, text: url });
    last = match.index + url.length;
  }
  if (last < text.length) pieces.push({ url: false, text: text.slice(last) });
  return pieces;
}

function Link({ url }) {
  const href = url.startsWith("www.") ? `https://${url}` : url;
  return (
    <a className="inline-link" href={href} target="_blank" rel="noopener noreferrer nofollow">{url}</a>
  );
}

// Text with clickable links (no highlighting).
export function Linkified({ text }) {
  return splitUrls(text).map((p, i) => (p.url ? <Link key={i} url={p.text} /> : <span key={i}>{p.text}</span>));
}

// Result snippets: the server sends [{text, hit}] pieces.
export function Highlighted({ segments, links = false }) {
  return segments.map((s, i) => {
    const inner = links ? <Linkified text={s.text} /> : s.text;
    return s.hit ? <mark key={i}>{inner}</mark> : <span key={i}>{inner}</span>;
  });
}

const escapeRegExp = (word) => word.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");

// Full documents: mark every query word, make addresses clickable.
export function RichText({ text, terms = [] }) {
  const words = [...new Set(terms.filter(Boolean))].sort((a, b) => b.length - a.length);
  const matcher = words.length
    ? new RegExp(`(?<![\\p{L}\\p{N}_])(?:${words.map(escapeRegExp).join("|")})(?![\\p{L}\\p{N}_])`, "giu")
    : null;
  return splitUrls(text).map((p, i) => {
    if (p.url) return <Link key={i} url={p.text} />;
    if (!matcher) return <span key={i}>{p.text}</span>;
    const out = [];
    let last = 0;
    for (const m of p.text.matchAll(matcher)) {
      if (m.index > last) out.push(p.text.slice(last, m.index));
      out.push(<mark key={`${i}-${m.index}`}>{m[0]}</mark>);
      last = m.index + m[0].length;
    }
    if (last < p.text.length) out.push(p.text.slice(last));
    return <span key={i}>{out}</span>;
  });
}
