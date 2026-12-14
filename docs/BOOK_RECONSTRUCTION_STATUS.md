# Book reconstruction development status

The approved scope is recorded in [GOAL.md](../GOAL.md). This is a development branch, not an announcement of production readiness.

## Batch 1: image import foundation

- Existing Images to PDF action accepts multiple files; filenames are naturally sorted.
- One image is decoded at a time, EXIF orientation is applied, and each PDF page uses its own image dimensions.
- Atomic output via QSaveFile preserves an existing destination when an image is unreadable.
- A native smoke test creates 200 synthetic images in reverse order, checks PDF page count/order, and checks preservation of an existing output when a corrupt image is supplied.
- Existing single-image API remains compatible. No new external dependencies.
- Native compile and smoke results are pending GitHub CI. Android content URI and device testing are pending.

## Not implemented yet

Image cleanup/dewarping, folder/ZIP/camera imports, persistent resumable projects, layout-aware OCR, editable reconstruction and DOCX export, proofreading, structural PDF editing and remaining acceptance gates in GOAL.md.
