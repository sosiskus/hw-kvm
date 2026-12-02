const fs = require('fs');
const path = require('path');
const htmlMinifier = require('html-minifier-terser');

const readPublic = (file) => fs.readFileSync(path.join(__dirname, 'public', file), 'utf-8');

// <link rel="stylesheet" href="..."> -> <style>...</style>, remote hrefs are downloaded
async function inlineStylesheets(html) {
  for (const [tag, href] of html.matchAll(/<link\s+rel="stylesheet"\s+href="([^"]+)"\s*\/?>/g)) {
    let css;
    if (/^https?:\/\//.test(href)) {
      const response = await fetch(href); // follows redirects
      if (!response.ok)
        throw new Error(`${href}: HTTP ${response.status}`);
      css = await response.text();
    } else {
      css = readPublic(href);
    }
    // function replacement: "$" in css is not a pattern
    html = html.replace(tag, () => `<style>${css}</style>`);
  }
  return html;
}

async function build() {
  const html = (await inlineStylesheets(readPublic('index.html')))
    .replace('<script src="script.js"></script>', () => `<script>${readPublic('script.js')}</script>`)
    .replace('<object data="logo.svg" type="image/svg+xml"></object>', () => readPublic('logo.svg'));

  const minified = await htmlMinifier.minify(html, {
    collapseWhitespace: true,
    removeComments: true,
    minifyCSS: true,
    minifyJS: true,
  });

  const outDir = path.join(__dirname, 'out');
  fs.mkdirSync(outDir, { recursive: true });
  fs.writeFileSync(path.join(outDir, 'optimized.html'), minified);
  fs.writeFileSync(
    path.join(outDir, 'mainPageLanding.cpp'),
    `#include "httpServer.h"\nconstexpr std::string_view HttpServer::mainPageLanding = R"V0G0N(${minified})V0G0N";\n`,
  );

  console.log('Done: ./out/optimized.html, ./out/mainPageLanding.cpp');
}

build().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
