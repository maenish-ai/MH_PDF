# Book reconstruction development status

The approved scope is recorded in [GOAL.md](../GOAL.md). This is a development branch, not production readiness.

## Batch 1: image import foundation

Multiple files, numeric filename order, EXIF orientation, one-image-at-a-time decoding, atomic PDF output and a native 200-image smoke test. First source CI failed on two Arabic labels; those labels were corrected without changing the audit.

## Batch 2: editable text project

- Local PDF-to-text recognition uses existing Tesseract with TXT and TSV outputs.
- Folder project stores a source SHA-256, recognition settings, page PNGs and atomic per-page JSON with original and edited text, word positions and confidence.
- Existing completed pages are skipped on resume; the source digest and settings must match.
- Page-by-page review with original scan and editable text, low-confidence count and explicit save.
- Text-only DOCX (OOXML package), digital PDF and UTF-8 TXT exports; no original layout or figures reconstructed yet.
- Native smoke verifies bilingual recognition, retained edits on resume, actual text in PDF and editable DOCX XML. Native compile, smoke and device results remain pending.

## Batch 3: photo-to-project and scan preparation

- Create a project from a multiple-photo selection or an image folder without manually opening an intermediate PDF. A retained source PDF stays in the project.
- Optional grayscale local illumination correction and conservative small-angle deskew; original and cleaned previews are separate. No perspective or curved-page correction yet.
- Resume from the editor, and navigate recognized low-confidence words for manual review.
- Synthetic illumination/ink preservation check is part of the native book smoke.
- Native build and smoke remain required.

## Batch 4: initial layout reconstruction

- OCR paragraph/block/line metadata and bounds are retained. Heuristics identify candidate headings and lists.
- A conservative detector identifies a clear, complete ruled table grid and assigns recognized words to cells; ambiguous grids are not reconstructed.
- Per-region review and editing, with explicit application; unreviewed original OCR text is not silently replaced.
- Editable Word tables and text-based PDF tables, with an opt-in structured export that preserves manually edited plain-text pages.
- Native synthetic table and Word XML cell tests added; not yet verified on real scanned tables or multilingual layouts.

## Batch 5: review and edit recovery

- Idle per-page autosave, page jump, bounded saved revision history and explicit restore.
- Exact whole-book replacement, reported affected matches/pages and recoverable saved revisions.
- Local candidate spelling suggestions from high-confidence page words and the user's persisted dictionary; no automatic changes.
- Explicit re-recognition of a selected page; the previous saved text/layout is retained in bounded history.
- Native smoke assertions for dictionary suggestions, replace and restore added.
- The Windows/Android native compile error in the filename collator was fixed with brace initialization; the latest complete CI result remains pending.

## Not implemented yet

Perspective/dewarping and page splitting, ZIP/camera image imports, advanced layout/illustration preservation, complex and borderless tables, advanced language models, full rich formatting, structural PDF editing, Android OCR packaging and remaining acceptance gates in GOAL.md.
