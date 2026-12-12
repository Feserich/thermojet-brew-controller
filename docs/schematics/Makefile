# Regenerate all hardware figures (SVG + PNG) into ../img
# Requirements: uv (fetches schemdraw on the fly), rsvg-convert (librsvg)

IMG := ../img
FIGS := $(basename $(wildcard fig*.py))
SVGS := $(addprefix $(IMG)/,$(addsuffix .svg,$(FIGS)))
PNGS := $(SVGS:.svg=.png)

PY := uv run --no-project --with schemdraw==0.23 python

all: $(PNGS)

$(IMG)/%.svg: %.py common.py
	$(PY) $<

$(IMG)/%.png: $(IMG)/%.svg
	rsvg-convert -b white -z 1.6 $< -o $@

clean:
	rm -f $(SVGS) $(PNGS)

.PHONY: all clean
.SECONDARY: $(SVGS)
