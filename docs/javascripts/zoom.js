// A picture in a page opens at full size over the page when clicked; a
// click anywhere or Esc closes it. Listened for on the document, so it
// holds for pages loaded later without a full reload.
(function () {
  function close() {
    var open = document.querySelector(".zoom-overlay");
    if (open) open.remove();
  }
  document.addEventListener("click", function (event) {
    if (document.querySelector(".zoom-overlay")) {
      close();
      return;
    }
    var picture = event.target.closest(".md-content img");
    if (!picture || picture.closest("a")) return;
    var overlay = document.createElement("div");
    overlay.className = "zoom-overlay";
    var large = document.createElement("img");
    large.src = picture.currentSrc || picture.src;
    large.alt = picture.alt;
    overlay.appendChild(large);
    document.body.appendChild(overlay);
  });
  document.addEventListener("keydown", function (event) {
    if (event.key === "Escape") close();
  });
})();
