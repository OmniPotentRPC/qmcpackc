-- Rewrite relative Org file links and figure paths for Sphinx.
function Link(el)
  local target = el.target
  if not target or target:match("^https?://") or target:match("^mailto:") or target:match("^#") then
    return nil
  end
  target = target:gsub("^file:", "")
  target = target:gsub("%.org(#.*)$", ".html%1")
  target = target:gsub("%.org$", ".html")
  el.target = target
  return el
end

function Image(el)
  if el.src then
    local src = el.src:gsub("^file:", "")
    src = src:gsub("^%.%./%.%./figures/", "/_static/figures/")
    src = src:gsub("^%.%./figures/", "/_static/figures/")
    src = src:gsub("^figures/", "/_static/figures/")
    el.src = src
  end
  return el
end
