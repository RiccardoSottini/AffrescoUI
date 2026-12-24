"""The Toolbox sweep's tools, one module each (common.py says what a module has). MODULES lists them in the strip's
order; a new tool's module is added here."""

from . import ask, cut, draw, forms, lens, sculpt, style, use

MODULES = [use, ask, sculpt, lens, forms, cut, draw, style]
