// Reading controls only. Every table and section is available in the HTML.
const themeButton = document.querySelector("#theme");
const systemDark = window.matchMedia("(prefers-color-scheme: dark)").matches;
function setTheme(dark) {
  document.documentElement.dataset.theme = dark ? "dark" : "light";
  themeButton.setAttribute("aria-pressed", String(dark));
}
setTheme(systemDark);
themeButton.hidden = false;
themeButton.addEventListener("click", () => setTheme(document.documentElement.dataset.theme !== "dark"));

for (const figure of document.querySelectorAll(".comparison")) {
  const button = figure.querySelector("button");
  const graphic = figure.querySelector(".bars");
  const table = figure.querySelector(".table-wrap");
  table.hidden = true;
  button.hidden = false;
  button.addEventListener("click", () => {
    const showTable = table.hidden;
    table.hidden = !showTable;
    graphic.hidden = showTable;
    button.textContent = showTable ? "Show chart" : "Show table";
    button.setAttribute("aria-expanded", String(showTable));
  });
}

for (const filter of document.querySelectorAll(".filter")) {
  const input = filter.querySelector("input");
  const status = filter.querySelector("output");
  const rows = Array.from(document.querySelectorAll("#" + input.getAttribute("aria-controls") + " tbody tr"));
  filter.hidden = false;
  input.addEventListener("input", () => {
    const term = input.value.trim().toLowerCase();
    let count = 0;
    for (const row of rows) {
      row.hidden = !row.textContent.toLowerCase().includes(term);
      if (!row.hidden) count++;
    }
    status.textContent = count + " of " + rows.length + " shown";
  });
}
