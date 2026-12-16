// EmptyState.jsx - the picture on the "no results" page: a magnifier over an empty stack.

export default function EmptyState() {
  return (
    <svg className="empty-art" viewBox="0 0 160 110" aria-hidden="true" focusable="false">
      <path d="M80 14 122 34 80 54 38 34Z" fill="#dbeafe" stroke="#93c5fd" strokeWidth="2" strokeLinejoin="round" />
      <path d="M38 48 80 68 122 48" fill="none" stroke="#bfdbfe" strokeWidth="5" strokeLinecap="round" strokeLinejoin="round" />
      <path d="M38 62 80 82 122 62" fill="none" stroke="#dbeafe" strokeWidth="5" strokeLinecap="round" strokeLinejoin="round" />
      <circle cx="104" cy="70" r="16" fill="#fff" stroke="#1d4ed8" strokeWidth="5" />
      <path d="M116 82 132 98" stroke="#1d4ed8" strokeWidth="7" strokeLinecap="round" />
      <text x="104" y="77" textAnchor="middle" fontSize="20" fontWeight="700" fill="#1d4ed8">?</text>
    </svg>
  );
}
