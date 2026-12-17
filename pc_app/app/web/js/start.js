// Before the rest: when one of the files of the page does not come, the page is asked for again.
addEventListener("error", e => {
  if (e.target instanceof HTMLScriptElement || e.target instanceof HTMLLinkElement) setTimeout(() => location.reload(), 500);
}, true);
