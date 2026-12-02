const fs = require('fs');
const path = require('path');
const htmlMinifier = require('html-minifier-terser');

const publicDir = path.join(__dirname, 'public');
const outDir = path.join(__dirname, 'out');

const readPublic = (file) => fs.readFileSync(path.join(publicDir, file), 'utf-8');

// firstConfig.html, first-config.html -> first_config
const toSnakeCase = (name) =>
  name
    .replace(/([a-z0-9])([A-Z])/g, '$1_$2')
    .replace(/[^A-Za-z0-9]+/g, '_')
    .replace(/^_+|_+$/g, '')
    .toLowerCase();

// remote stylesheets are downloaded once for all pages
const downloads = new Map();
async function download(url) {
  if (!downloads.has(url)) {
    const response = await fetch(url); // follows redirects
    if (!response.ok)
      throw new Error(`${url}: HTTP ${response.status}`);
    downloads.set(url, await response.text());
  }
  return downloads.get(url);
}

// function replacements: "$" in css/js is not a pattern
async function inline(html) {
  for (const [tag, href] of html.matchAll(/<link\s+rel="stylesheet"\s+href="([^"]+)"\s*\/?>/g)) {
    const css = /^https?:\/\//.test(href) ? await download(href) : readPublic(href);
    html = html.replace(tag, () => `<style>${css}</style>`);
  }
  for (const [tag, src] of html.matchAll(/<script\s+src="([^":]+)"\s*><\/script>/g))
    html = html.replace(tag, () => `<script>${readPublic(src)}</script>`);
  for (const [tag, data] of html.matchAll(/<object\s+data="([^":]+\.svg)"[^>]*><\/object>/g))
    html = html.replace(tag, () => readPublic(data));
  return html;
}

async function build() {
  fs.mkdirSync(outDir, { recursive: true });

  for (const file of fs.readdirSync(publicDir).filter((f) => f.endsWith('.html'))) {
    const name = toSnakeCase(path.basename(file, '.html'));
    const minified = await htmlMinifier.minify(await inline(readPublic(file)), {
      collapseWhitespace: true,
      removeComments: true,
      minifyCSS: true,
      minifyJS: true,
    });

    fs.writeFileSync(
      path.join(outDir, `${name}.cpp`),
      `#include "httpServer.h"\nconstexpr std::string_view HttpServer::${name} = R"V0G0N(${minified})V0G0N";\n`,
    );
    console.log(`${file} -> ./out/${name}.cpp (HttpServer::${name})`);
  }
}

build().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
