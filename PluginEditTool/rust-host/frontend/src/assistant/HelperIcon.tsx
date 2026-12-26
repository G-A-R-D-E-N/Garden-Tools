/** The helper's mark: a speech bubble holding a seedling, drawn on the same 24px line grid as the app's other icons. */
export default function HelperIcon({ size = 24 }: { size?: number }) {
  return (
    <svg
      className="assistant-mark"
      width={size}
      height={size}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth={1.8}
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true"
      focusable="false"
    >
      <path d="M12 2.8c-5.1 0-9.2 3.5-9.2 8 0 2.4 1.2 4.6 3.2 6.1L5.3 21l4.6-2.4c.7.1 1.4.2 2.1.2 5.1 0 9.2-3.5 9.2-8s-4.1-8-9.2-8Z" />
      <path d="M12 15v-4.2" />
      <path d="M12 10.8c0-2.3-1.7-3.9-4.3-3.9 0 2.3 1.7 3.9 4.3 3.9Z" />
      <path d="M12 10.8c0-2.3 1.7-3.9 4.3-3.9 0 2.3-1.7 3.9-4.3 3.9Z" />
    </svg>
  );
}
