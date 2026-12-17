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

## Batch 6: safe archive import and two-page spreads

- Local ZIP import using pinned MIT-licensed miniz 3.1.2. No shell, no external executable, no network. Generated temporary filenames only; reject unsafe names, duplicate names, symlinks and special entries, encrypted/unsupported images, excessive counts, decompressed sizes and ratios. Bound archive allocations to 64 MiB and total extracted image bytes to 4 GiB. Verify CRC and image decoder support before use.
- Optional center split of wide photographs, with left-first or right-first reading order. Originals remain untouched. Off-center gutters, automatic detection and perspective correction are not implemented.
- Native smoke inputs include a deflated archive with numeric names, traversal, high-compression data, symlink and bad CRC; a colored spread verifies right-first PDF output. Tests must pass on CI before acceptance.
- Vendored license included in SBOM and Windows deployment and embedded as a resource.

## Validation and packaging fixes

- Previous CI (49370285914): source audits, Android signed test APK build, Windows compile/startup/interaction, bilingual searchable OCR and 200-image import passed. The new editable book smoke failed without a stage-specific diagnosis.
- The Windows provider bundle only included the PDF renderer configuration. Added TXT/TSV configuration files and switched editable OCR to explicit renderer variables; verified that both outputs are produced by local Tesseract 5.5.0 on a synthetic English image. This addresses a likely cause, not a confirmed native retest.
- Added stage markers and error-key logging to the book smoke without weakening any assertion.

## Batch 7: photo review and OCR settings

- A file-selection/folder review stage performs numeric sorting, streams SHA-256 hashes to flag byte-identical duplicates, and offers preview, manual ordering and removal before recognition. No automatic deletion; perceptual duplicates and missing-page inference remain open.
- The chosen order is preserved in the source PDF. ZIP images retain their numeric archive order; interactive ZIP review is not implemented.
- Arabic, English or bilingual recognition and a 100–300 DPI choice apply to PDF, selected images, folders and archives; existing project settings are retained on resume.
- Native batch-image assertions cover explicit order and exact duplicate detection. No claim of native test success until CI reports it.

## Batch 8: additional editable document formats

- Standalone XHTML/HTML, EPUB 3 package with navigation and ODT via Qt's ODF writer. Plain text and reviewed table cells are preserved in these exports; illustrations and original-layout fidelity remain open.
- Package size limits and an independent aggregate structure limit protect export memory. Reserved project artifacts, including a relocated project's retained source PDF, cannot be replaced by exports.
- Windows book smoke now exports and parses HTML, EPUB and ODT, checks editable cell content and rejects overwriting the retained source. EPUB conformance with EPUBCheck and actual third-party reader/office opening remain unverified.

## Batch 9: manual crop and projective correction

- Four normalized corner points in a source-page preview define a convex quadrilateral, which is mapped onto a bounded rectangular image for per-page recognition. Original scan retained, invalid/crossed corner order rejected. Geometry persists on subsequent recognition.
- Processed previews use generated filenames and are committed before updating page metadata; the old processed preview is removed only after the metadata save succeeds. Recognition failure retains the earlier saved editable text.
- Added synthetic geometry assertions; native UI interaction and photographed-book accuracy must still be tested. This is manual planar perspective/crop, not automatic border finding or curved-page dewarping.
- ODT output is buffered before the atomic destination write.

## Batch 10: large-book acceptance harness

- Expand native numeric-order and atomic output coverage to 200, 500 and 1000 generated images, with manual-order and duplicate detection assertions retained.
- Add Windows 200-page OCR benchmark using a repeated, synthetic bilingual image with known reference text. Verify partial recognition, pause and resume, survival of a manual edit, nonempty bilingual OCR on every page, and editable DOCX creation.
- Report measured normalized CER/WER, import/OCR/export durations and sampled application peak working set (excludes OCR child processes). Synthetic acceptance thresholds: CER <= 30%, WER <= 50%; not a claim of real-book accuracy.
- The 200-page OCR benchmark is a CI gate; the command supports up to 1000 pages for explicit larger runs. Native results, 500/1000-page OCR, real photographed books and low-RAM hardware validation remain pending.

## Batch 11: paragraph-level formatting

- Persist validated style properties on reviewed paragraph/heading/list regions: font family and point size, bold/italic/underline, preset color and alignment.
- Emit OOXML run/paragraph formatting (including complex-script font sizes), XHTML/EPUB CSS, and Qt text formats for PDF/ODT. No arbitrary markup or CSS from project input.
- Extend native export tests to inspect actual DOCX formatting and XHTML CSS. Font substitution and appearance in external applications remain unverified.
- Formatting is region-wide, not inline rich-text spans; plain-text edits may invalidate reconstructed structure, as previously documented.

## Batch 12: selected-page and print-layout export

- Select a contiguous range of original project pages for all exports; pages outside the requested range need not be recognized. Reflow may change the printed page count.
- A3/A4/A5 or bounded custom paper dimensions and equal margins are applied to digital PDF and DOCX. Black-text mode overrides paragraph foreground colors. These are file export settings, not physical printer duplex/booklet control.
- Native assertions verify a one-page A5 PDF, invalid range rejection and DOCX page/margin metadata. CI results pending.

## Batch 13: conservative page-boundary proposal

- Detect a dominant bright connected sheet against a dark border, fit four straight edge segments on a bounded preview, and reject ambiguous, cropped, highly curved or irregular shapes.
- Suggest the corners in the existing perspective review dialog; the user must explicitly apply the correction, and manual selection remains available. This is not automatic batch cropping or curved-page dewarping.
- Native smoke checks a synthetic skewed quadrilateral and rejects an ambiguous blank page. Real photographed-page accuracy and CI remain pending.

## Batch 14: recognition mode and review queue

- Re-recognize an individual page with Tesseract automatic layout, single-block or sparse-text segmentation; persist the selected mode for subsequent runs. No automatic accuracy improvement claim.
- Asynchronously collect unprocessed, empty and low-confidence pages. Explicit per-page review flag persists; text/layout changes and revision restore invalidate it.
- Added native review-queue assertions for flags, explicit review and later edits. All new behavior requires native CI verification.
- Confidence flags are review aids, not proof of accuracy.

## Batch 15: portable source and dependency retry

- New PDF-based projects retain a verified source.pdf copy atomically, using streaming SHA-256 and a bounded 8 GiB input size. Existing retained files are never replaced with mismatched content.
- Resume and single-page recognition prefer the retained local source even when the original external file still exists. Older external-only projects remain supported.
- Native smoke assertions check retained content identity and path resolution after a simulated relocation. Actual folder relocation and crash-injection tests remain outstanding.
- CI 49377811420 Android compilation linked both ABIs, but Gradle package dependency downloads failed with HTTP 429. Limit retries to this documented transient error (three attempts total); signing and all validation gates remain required.
- Previous full CI 49375396904 passed. Repeated synthetic bilingual 200-page benchmark: CER 0.20, WER 0.25, OCR 81641 ms, import 2631 ms, export 40 ms, sampled app peak 46878720 bytes (excludes OCR child processes); preserved checkpoint edit. These are not real-book measurements.

## Batch 16: non-destructive page rotation and crop reset

- Individual page recognition can keep its previous orientation, or select a clockwise 0/90/180/270-degree rotation applied after the saved crop. Orientation persists in the page record.
- Explicitly reset the manual perspective crop and re-recognize the original page. Source preview remains unchanged; existing text revision recovery continues to apply.
- Native synthetic pixel-position test checks orientation and rejects unsupported angles. UI and OCR verification pending.

## Native startup regression fix

- CI 49377811420 failed Windows startup at Main.qml:1383 because the custom FileDialog property "options" shadows Qt's final property. Renamed it to bookExportSettings and added a source regression check.
- Android code linked both ABIs but Maven dependency requests returned HTTP 429; the retry added in batch 15 preserves build/signature checks. New combined CI is required.

## Batch 17: optional image enhancement

- Per-page opt-in median noise reduction, mild sharpening and local adaptive thresholding; persist the choice on re-recognition and allow disabling it.
- Grayscale processing is non-destructive, with a 16-million-pixel bound and O(width) scratch memory for thresholding. This is not curved-page dewarping.
- Synthetic assertions verify speckle removal, stroke retention, threshold output and unchanged source; actual OCR accuracy improvement remains unmeasured.

## Batch 18: photo review hints

- Flag gaps in comparable numeric filename sequences and visually similar candidates within a bounded 32-photo lookback using a grayscale difference hash, aspect ratio and information-content check.
- These are hints only; filenames do not establish missing book pages and similar layouts may produce false positives. Nothing is deleted automatically.
- Native fixture uses separate files with slightly different brightness and a filename gap. Perceptual matching over an entire book and validation against real page content remain open.

## Batch 19: preserve original illustration regions

- Explicit rectangular region selection from the original page preview, persisted separately from OCR text and layout. Re-recognition retains these regions. Remove the last saved region without modifying the source.
- Embed cropped PNGs as independent images at the end of the corresponding page's reconstructed text: DOCX DrawingML with media relationships, HTML inline data, EPUB manifest assets, and Qt PDF/ODT document images. TXT remains text-only.
- Up to 16 regions per page, 1000 per export, 16 million aggregate cropped pixels and 32 MiB compressed image data. Fail rather than silently omit image content if limits are exceeded.
- Native smoke and package parsing verify distinct images plus editable text. External application rendering and real photographed figures still require validation. No automatic figure detection or mathematical equation transcription claim.

## Batch 20: measured OCR progress and remaining time

- Report actual completed page count (including already recognized pages on resume), elapsed time and a remaining-time estimate based on completed new page processing times.
- Display progress bar and ETA; until the first new page finishes, report that the estimate is not yet available. Single-page re-recognition reports one-page work.
- Extend the 200-page benchmark to verify pause progress and completion ETA. Performance estimate is not a deadline guarantee and native verification remains pending.

## Batch 21: whole-book text search

- Asynchronous local search across saved editable page text, case matching option, bounded first 500 hits, excerpts, recognized-page coverage, jump to page and select the matching text.
- Unrecognized pages are excluded and reported through coverage. Search makes no changes to text and is separate from global replacement.
- Native assertions verify case-insensitive retrieval, case-sensitive distinction and rejection of blank queries. UI interaction and native CI verification remain pending.

## Batch 22: retain actual source photo files

- Photo/folder/ZIP imports preserve byte-identical local photo copies in a generated originals directory, with SHA-256, size, source basename and zero-based page/spread mapping.
- Stream copies with 256 MiB per-file, 4 GiB aggregate and 10,000-photo limits. Validate decoded images, generate safe names and stage atomically before generating the source PDF from retained copies.
- Reject export into originals; no source overwriting. A failed PDF generation removes the newly staged photo directory. Native test verifies bytes, spread mapping and refusal to overwrite an existing retained collection.
- ZIP imports retain extracted image bytes, not the archive itself or original archive entry names. Interrupted initialization after original retention but before PDF creation may require a fresh project; crash recovery for that interval and actual native tests remain open.

## Batch 23: editable region ordering and insertion

- Insert paragraphs and rectangular editable tables, remove regions and change their reading order before saving a page's layout. New table cells remain editable through the tab-separated region editor.
- When plain text has been manually changed, open the region editor from that current text rather than stale OCR layout, preventing accidental replacement of corrected text.
- Native save/export/restore assertion for a manually added paragraph and table. UI and native CI results pending.
- CI 49388667713 stopped at Arabic catalog audit because a format abbreviation appeared in an Arabic instruction. Translated the text, retaining the original audit; verified no stray Latin words under its rules.

## Batch 24: persistent text redo

- Bounded per-page undo and redo stacks for saved text and region formatting, up to ten snapshots and 4 MiB per stack. A new edit invalidates redo; oversized snapshots clear that stack rather than silently skipping an intermediate edit.
- Native assertions verify redo, undo again and invalidation after a new edit. This is saved text/layout history, not an undo of OCR geometry, recognition metadata, or image-region selection. Native CI pending.

## Batch 25: native compilation regression repair

- CI 49389157907 passed source/localization gates but both native compilers rejected calling non-const QDir::rename on a const directory in retainPhotos. Make the local directory mutable; retain the same atomic rename and validation. No test removed. Combined native retest pending.

## Batch 26: recover interrupted photo initialization

- Persist recognition settings inside the atomically retained photo index. Reopening a project interrupted after original retention but before book.json offers explicit recovery, verifies generated filenames, file sizes, SHA-256, page mapping and image readability before regenerating source.pdf.
- Retain photo copies on PDF generation failure so a user can retry. Refuse unrelated folders, symlinks and mismatched photo bytes. Recovery is for this specific interruption window, not arbitrary crash corruption.
- Native fixture verifies successful recovery of retained paths and settings and rejects a modified retained image. Native CI pending.

## Batch 27: manual symmetric line-bow correction

- Add bounded, user-selected vertical bow correction (-8% to +8% of page height) after perspective and rotation, before cleanup. A monotonic per-column transform retains top/bottom edges and color; zero disables it. Persist the setting with the page.
- Native synthetic fixture verifies a bowed horizontal stroke becomes straight, edge pixels and source remain unchanged, and invalid strength is rejected.
- This is a limited symmetric manual approximation, not general automatic curved-page dewarping, asymmetric binding distortion, or a measured OCR improvement. Native verification pending.

## Batch 28: opt-in automatic boundary correction

- Persist a project-wide automatic-crop setting, off by default, for PDF, photo, folder and archive import. Only newly recognized pages are eligible; use the existing conservative quadrilateral detector, and retain the full source when a safe correction cannot be proposed.
- Persist the chosen corners and flag automatically cropped pages for review. Manual single-page correction and reset remain available; resume and interrupted-photo recovery retain the project setting.
- Added an end-to-end native two-page fixture for clear and ambiguous page boundaries, plus review-queue inclusion even with no low-confidence words. Native verification and real-book validation remain pending.

## Batch 29: append pages from a PDF without re-recognizing saved pages

- Append another PDF to an existing project using local qpdf, with source digest, page-count, size and PDF validation. Publish a new versioned source first, then atomically update the manifest. Keep initial source and all page records; discard previous generated version only after successful manifest update.
- Resume recognition for missing pages only. Reject self-append and export over any generated source version. Failed OCR after source commit remains resumable. No full-book rasterization by append.
- Native smoke asserts page count doubles, new pages recognized, old editable record byte-equivalent as JSON, initial source digest unchanged and source overwrite rejected. Native verification pending.
- Requires local qpdf and Tesseract; appending raw photos directly to an existing project, insertion/reordering at arbitrary page positions and full crash injection are not yet implemented.

## Batch 30: per-page OCR language selection

- Single-page re-recognition can keep the stored language, use the project language, or explicitly select Arabic, English or bilingual recognition. Store the effective language with the page, not the project.
- Validate local language arguments and reject overrides for whole-book recognition. Other saved page records remain unchanged.
- Native fixture re-recognizes one page with bilingual data, resets it to the project language and checks that another page record did not change. Native CI and comparative accuracy are pending.

## Batch 31: continuous document reflow

- Optional continuous text flow removes forced source-page breaks in reconstructed DOCX/PDF/ODT/HTML/EPUB/TXT. Default remains source-page-separated export. Paragraphs, tables and saved figures retain sequence; not an automatic cross-page sentence-joining algorithm.
- Native synthetic PDF assertion checks two short original pages flow onto one output page, while default output remains two pages. Package assertions check DOCX page-break elements, HTML stylesheet and TXT separators. Native CI pending.

## Batch 32: append diagnostics and CI reliability

- CI 49460000626 reached BOOK_SMOKE_APPEND then returned a generic append error. Replace the intermediate grouped merge/copy with one staged qpdf merge. A merge exit 3 may produce a candidate, but a separate strict qpdf --check must return success before publication. No acceptance gate is disabled. Distinguish provider, validation and publication failures, logging only numeric provider exit codes in the smoke harness.
- Add isolated native-provider fixture merge/check to the Windows smoke script, and reopen the existing project on asynchronous append failure. Actual root cause and fix success are not established until the new CI runs.
- Android linked both ABIs but Maven returned HTTP 429 on all three attempts. Cache public Gradle module dependencies and wrapper distributions to reduce repeat downloads; no credentials or signing keys are cached. First cold-cache build may still fail.

## Batch 33: semantic heading levels and navigation

- Allow six heading levels for reviewed text regions. Validate integer levels; old heading records default to level 2.
- Export Word heading styles and outline levels with a styles part and relationship, XHTML semantic heading tags and stable anchors, EPUB contents links to actual saved headings (page link fallback), Qt document heading levels.
- Extend native region fixture and independent package assertions for heading style and EPUB navigation. No claim of full nested TOC, external Office/EPUB reader validation or automatically detected heading hierarchy. Native CI pending.

## Batch 34: read-only project integrity inspection

- Asynchronously verify the active source digest, saved page record identity and layout validity, original and referenced processed preview headers. Distinguish unrecognized pages from invalid records; show counts and first 500 affected pages with navigation.
- No automatic repair or file modification. Header readability does not prove complete image decoding, original-photo archive integrity, or OCR accuracy.
- Native fixture checks intact project and detects a deliberately invalid page index before restoring the test fixture. Native CI pending.

## Batch 35: atomic source publication on Windows

- CI 49463333521: source audit and signed Android APK passed. Windows independent qpdf merge and strict check passed; the native append failed specifically at source publication (book.error.append_publish).
- Replace rename of the validated staged PDF with a streaming QSaveFile publication, verifying SHA-256 before commit and destroying the validating QPdfDocument before publication. Never overwrite an existing version. Existing manifest remains authoritative until the new file is committed.
- Add native assertions for mismatched digest, unsafe filename, successful verified publication and refusal to overwrite. The precise OS-level cause of rename failure is unconfirmed; native retest required.

## Not implemented yet

Automatic batch geometry, curved-page dewarping and automatic gutter detection, camera/scanner imports, ZIP manual reorder and perceptual duplicates, advanced layout/illustration preservation, complex and borderless tables, advanced language models, full rich formatting, structural PDF editing, Android OCR packaging and remaining acceptance gates in GOAL.md.


## Batch 36: cancellable ZIP import and decoded-image size regression

- ZIP extraction now observes the book cancellation flag during entry enumeration, between files and during streamed decompression. A cancelled operation removes its staged output, returns no partial image list and is reported as paused rather than corrupt input. Restarting ZIP import still starts extraction again; no resumable ZIP state is claimed.
- Native smoke exercises cancellation after a staged output exists and rejects an oversized valid PNG after a normal page, with cleanup assertions. The 64-megapixel budget matches the photo importer. Native build and regression results remain pending.

## Batch 37: retained original-photo integrity checks

- Reuse the recovery verifier for a read-only audit of retained photo filenames, lengths, SHA-256 digests, page sequence and bounded readable image headers. New photo projects record the expected originals and index digest in the manifest; older projects with an existing originals directory are checked without requiring migration. Missing originals in older manifests without that marker cannot be inferred reliably.
- Add Arabic/English audit results independent of the source PDF checksum and native assertions for intact and tampered retained photos. No automatic repair, full image decode or protection against coordinated edits to all metadata is claimed. Native verification pending.

## Batch 38: optional dark-gutter spread estimation

- Add opt-in left-first and right-first modes for wide photo spreads. A bounded grayscale sample finds a single narrow, dark, vertically persistent binding shadow in the central third. Ambiguous or absent evidence falls back to the established center split; source pixels are retained without deletion. Existing modes 0–2 keep their behavior.
- Photo retention and recovery accept the new persisted modes; Arabic and English controls explain the fallback. Synthetic regression covers off-center shadow, competing shadows and blank image. Native verification pending; not general curved or light-gutter detection.

## Batch 39: editable line and paragraph spacing

- Add per-text-region line spacing (100–200%) and after-paragraph spacing (0–36 pt) in the bilingual layout editor, validate persisted numeric values, and propagate to DOCX, HTML/EPUB and Qt document PDF/ODT export. Existing records without spacing preserve previous export behavior; tables are unchanged.
- Extend native invalid-value checks and independent DOCX/HTML XML assertions. TXT intentionally has no rich styling. Native verification and external viewer comparison pending.

## Batch 40: review and reorder ZIP imports before OCR

- ZIP import now extracts once into an owned private temporary directory and opens the existing photo review dialog (reorder, remove, exact/similar duplicate and filename hints on generated names). Only a distinct subset of the exact staged paths is accepted; no arbitrary path substitution. Staging stays alive until the import worker completes, and cancellation/rejection releases it.
- Native archive smoke checks permitted reorder/subset and rejection of empty, repeated and unknown paths. Existing direct ZIP import API remains available. Source archive is unchanged. Generated filenames do not preserve original entry names in review; archive UI lifecycle and native tests still require verification.

## Batch 41: archive provenance and cancellable photo retention

- Preserve validated archive entry names as display metadata and in the retained photo index, never as output paths. Filename gaps use original entry names and distinguish different parent folders. Reject oversized photos before inspection thumbnail decoding.
- Observe cancellation while validating and streaming original-photo retention; an interrupted unpublished staging directory is removed, while a published original set remains recoverable. Decoding an individual image or PDF generation is not immediately interruptible.
- Native archive smoke checks entry-name mapping, filename gap, pre-cancel cleanup and preserved provenance. Native verification pending.

## Batch 42: Windows archive failure isolation and cleanup

- CI 49488148875 passed source audits and Android APK build; Windows compiled and passed interaction, bilingual OCR and 200-image import, but the archive smoke returned exit 1 without a checkpoint. The append smoke was not reached.
- Close the ZIP image header reader before deleting rejected staged files, avoiding a possible Windows file-handle conflict in the oversized fixture. Keep all rejection/cleanup assertions and add non-sensitive checkpoints for each archive test stage. Exact failing assertion is not established until native retest.
- Bound verified source copying to its initial byte length and recheck the destination before committing; this does not claim concurrency-proof no-replace publication. Native retest remains required.

## Batch 43: cancellable provider execution and photo PDF generation

- CI 49500175686 passed source/localization/release audits, Windows native smoke (including ZIP, append, reconstructed exports and OCR), Android ARM64/ARMv7 APK build and the 200-page synthetic editable OCR/checkpoint benchmark. This is evidence for the previous head, not new changes or physical-device acceptance.
- Book OCR and staged qpdf append now observe cancellation in the provider wait loop, kill a running provider and discard its unpublished temporary outputs. Existing page JSON and authoritative source remain unchanged when cancelled before publication. Other provider operations do not use the book cancellation flag.
- Photo-to-PDF generation for book import/resume observes cancellation between images and spreads and before the atomic commit, retaining published originals for retry. A single image decode or writer finalization may still take time. Native regression schedules cancellation during single-page OCR and asserts the reviewed record is unchanged and pause is reported. New native verification pending.

## Batch 44: persistent non-destructive reconstructed output page organization

- Add a saved, validated list of distinct source-page indices to control the order and inclusion of all reconstructed exports. Existing projects default to source order. Output range controls refer to output positions; source-indexed OCR, review, edits and retained assets are unchanged. A bilingual output-order dialog supports moving, excluding, including and resetting pages; reopening reads the saved state. Appending a PDF preserves the existing output selection and appends new source indices. Invalid metadata fails closed for export/append and can be reset in the dialog.
- Native smoke checks invalid/duplicate/fractional selections, selected-page TXT output, and preservation of the selection through append. This is non-destructive output organization, not physical source deletion, arbitrary insertion or full logical-page editor navigation. Native verification pending.

## Batch 45: selected-region OCR and full-size benchmark entry point

- Recognize an explicitly selected rectangle of the original page locally with Tesseract, bounded pixel/file sizes and the saved page language. Review editable result before explicitly inserting/replacing plain text; no automatic change to saved page or layout. Native smoke covers recognizable text, invalid bounds and unchanged JSON. Native verification pending.
- Preserve the normal 200-page benchmark; run 500 and 1000 page synthetic benchmarks on main or when the explicit full_book_acceptance workflow input is selected for a final candidate. Scale timeout with page count. The new runs are not evidence of completed acceptance until executed; real varied book and low-memory device tests remain open.

## Batch 46: output-order audit repair and editable figure selection

- CI 49506608427 failed before native builds because compiler_guard_audit rejected QJsonValue::toInt(-1), although it is a valid QJsonValue overload. Validate finite numeric range first, then convert without a fallback argument; keep the guard unchanged.
- Add atomic validation and replacement of a page's complete figure crop list, with explicit selection, highlighted crop, reordering, crop replacement and selected removal in the bilingual workspace. Source pixels and text remain unchanged. Exports use saved figure order. Figures are still appended to the page's reconstructed text, not freely positioned within paragraphs; native and external-viewer verification pending.
- Native regression checks reorder, invalid crop rejection without modifying previous state, and restoration to one figure before export checks. Both localization files parse; native builds not yet verified.

## Batch 47: append selected photos to an existing reconstruction project

- Review and reorder selected photos, choose optional spread splitting, and append their verified staged PDF to an existing book using its current OCR/cleanup settings. Reuse the validated atomic source-version and manifest publication path; saved page records remain intact and the new pages are recognized without redoing completed pages.
- Photo snapshots are bounded and temporary. The merged source retains the page images, not independent byte-exact copies of newly appended photo files; the UI explicitly explains this limitation. The original initial photo index is unchanged. A future extension can retain appended original-photo batches independently with manifest-atomic publication.
- Native smoke checks missing-input rejection, unchanged prior manifest and page record, appended page recognition, source digest and export-order size. Localized strings parse. New native verification pending.

## Batch 48: retain appended photo originals with manifest-atomic provenance

- Appended photos now use a project-local uniquely named batch with original-byte copies and checked index. The same atomic book.json update publishes the batch descriptor, source version, page count and output order. Pre-publication failure removes the temporary batch; a crash can leave an unreferenced batch but cannot make it authoritative. Existing projects without descriptors remain compatible.
- Integrity audit checks referenced batch names, nonoverlapping source ranges, index digest, photo checksums and expected split-page counts. Protect batch directories from reconstructed exports; report separate bilingual integrity status. Reuse existing photo validation and staged PDF append. No automatic deletion of orphaned directories is implemented.
- Native regression covers preserved photo bytes, export protection, tamper detection and restored integrity. Localized JSON parses; native verification pending.

## Batches 49–58: coordinated advanced formatting delivery (one source commit)

Ten independently editable persisted paragraph properties: (49) explicit writing direction, (50) space before, (51) left indent, (52) right indent, (53) signed first-line/hanging indent, (54) strikethrough, (55) text background highlight, (56) keep paragraph together, (57) page break before, (58) letter spacing. Implement validated numeric/enum/boolean properties, a bilingual scrollable advanced dialog, DOCX and HTML/EPUB serialization, and corresponding Qt document formatting for PDF/ODT. Existing records remain compatible; TXT remains plain. Monochrome export removes text background highlight. Qt/ODT/EPUB reader pagination and script-specific letter spacing require native and external viewer verification.

Native smoke covers every invalid field and an all-options record; independent DOCX/XML and XHTML assertions cover serialized values. No native test success claimed for this new commit. This closes a coordinated formatting subset, not all GOAL requirements.

## Coordinated layout/OCR quality and integrity expansion

- Conservative borderless numeric-table candidate recognition (three or more aligned complete rows, two to eight columns, a numeric column and no intersecting unassigned words); preserve original OCR text and flag the candidate for human review. Existing ruled table detection remains first choice. This does not generalize to complex tables, missing/merged cells, multi-word cells or arbitrary column layouts.
- Validate OCR provider confidence and bounding boxes before storing words, retain page-level mean OCR confidence, word count and Arabic/Latin script counts. Expose those descriptive metrics in the bilingual editor; they are not language identification or measured OCR accuracy.
- Review queue flags inferred tables; integrity audit independently checks output order and figure crop metadata. Display archive entry names as plain text rather than markup. Native synthetic positive/negative layout, confidence metadata and invalid figure regression assertions added. Localized JSON parses; native test and real-book accuracy verification remain pending.

## Coordinated publication settings and clean print edition

- Persist optional bounded title, author and subject in the local project manifest, validate them before saving/export, and expose a bilingual metadata editor. Write document core properties in DOCX, title/author/subject in EPUB and HTML, title in digital PDF and Qt document metadata. No invented metadata or network operations.
- Landscape paper selection and an opt-in clean print style normalize paragraph/heading formatting and text colors only in the export; saved text/layout and original images remain unchanged. This is not a fully preserved original-layout reconstruction or image grayscale conversion. Custom PDF and external-reader pagination still require verification.
- Add native metadata rejection/roundtrip and A5 landscape checks, plus independent DOCX core-properties, clean-edition and EPUB/HTML metadata assertions. Localization JSON parses; native verification pending. No thousand-stage completion or full GOAL acceptance claimed.

## Coordinated editable table, figure history and print integrity delivery

- Validated persisted table options: header row, borders, visual direction, alignment, cell padding; bilingual table settings and safe row/column addition and removal of empty final rows/columns. Preserve all populated cells. DOCX writes actual table properties and repeated header, HTML/EPUB semantic header and table styles, Qt exports table formatting. External applications may differ in pagination and visual RTL ordering; these remain unverified.
- Figure crop changes now participate in bounded persisted Undo/Redo. Older snapshots without figure metadata preserve existing crops. Monochrome reconstructed exports convert cropped figure pixels to grayscale without modifying source assets. Landscape DOCX records explicit orientation.
- Native regression adds table validation, figure Undo/Redo; independent XML checks table properties and orientation. Both localization files parse. Prior workflow 49509470246 source audit passed but native jobs were cancelled by a later push; do not count as successful native verification. New native tests pending. No automatic merge or claim of full GOAL completion.

## Coordinated orientation, reading-order proposals and OCR overlays

- Optional local Tesseract OSD during new PDF/photo/ZIP import, persisted in the project and pending photo settings. Accept only supported right-angle rotations at orientation confidence >=15. Ambiguous/unavailable OSD leaves new pages unchanged and marks them for review. Explicit page-level automatic rotation fails without overwriting the saved record when uncertain; manual rotations remain available. Source scans remain intact. Appended pages inherit the manifest setting. No automatic correction accuracy claim without real rotated-book fixtures.
- Provide conservative, explicitly requested left-first/right-first two-column ordering for bounded sets of spatially separated regions. No changes to saved content until Apply; ambiguous/full-width or missing-coordinate layouts are rejected for manual review. Does not implement general multicolumn layout recognition.
- Persist exact OCR raster dimensions, show bounded low-confidence word rectangles only on the corresponding raw/processed preview, and flag orientation for review. Parser, column-order positive/negative and dimensions smoke assertions added; localized JSON parses. Native runtime and OSD accuracy verification pending.


## Coordinated layout candidate expansion

- Recognize up to eight independent table candidates per page, using the existing ruled-grid detector once and bounded conservative numeric borderless detection on unassigned words. Retain all unassigned text; inferred tables still require review. Multiple ruled grids, arbitrary merged cells, and real-book accuracy remain unverified.
- Extend explicit two-column reading-order proposals to keep wide headings above and below the body in order; refuse interleaved full-width headings instead of guessing. Preserve all region objects and require explicit Apply as before.
- Recognize additional Unicode bullet and numeric list prefixes, including Arabic-Indic digits and parenthesized numbering, without rewriting the original OCR text. Reject non-string font-family values in persisted style validation.
- Add native smoke assertions for multiple numeric tables, Unicode lists, heading-aware reading order, ambiguous heading rejection, and malformed font metadata. Native verification pending; no acceptance or main merge claimed.


## Coordinated proofreading integrity and layout audit repair

- CI 49514151498 failed the raw delimiter-count check because literal closing-parenthesis characters appeared in the list pattern and test. Encode these characters without raw unmatched delimiters; preserve the audit and list recognition behavior.
- Whole-book replacement now preflights every existing page record and projected text length before writes, rejecting malformed later pages without earlier changes. This is not a transactional guarantee against storage or concurrent-write failures.
- Preserve reviewed paragraph styling and table structure on replacement when the independently reconstructed text exactly matches the plain-text result; otherwise retain the existing plain-text fallback and revision history.
- Improve local proofreading suggestions for adjacent character transpositions; reject invalid confidence values and empty candidates, and deduplicate dictionary entries by Unicode NFC and case folding. No automatic correction.
- Native regression assertions cover preflight rejection, formatting retention, case-folded dictionary deduplication and transposed spelling suggestions. Native CI pending.


## Coordinated image enhancement and orientation safety

- Add selectable robust grayscale contrast (percentile endpoints, bounded twofold gain, low-dynamic-range fallback) and mild color-preserving luminance sharpening (bounded per-channel offset and alpha retention). Persist new filter IDs through existing per-page OCR processing; bilingual controls explain that earlier grayscale cleanup cannot be reversed by the color filter. Source is unchanged. No measured OCR improvement claimed.
- Reject oversized enhancement and cleanup rasters before allocating a converted image, keeping the existing 16-megapixel enhancement limit. Reject ambiguous duplicate orientation/confidence fields and embedded nulls in local OSD reports; retain manual orientation as fallback.
- Native smoke covers contrast gain, flat input, color/alpha retention, unsupported filter IDs, unchanged source and ambiguous OSD. Native verification pending; full curved-page dewarping and automatic language recognition remain open.


## Automatic symmetric line-bow proposal and review

- Add a bounded preview-based estimate for the existing symmetric monotonic dewarping transform. Compare horizontal ink concentration under candidate corrections, require distributed ink and clear improvement, reject competing or extreme corrections. Expose an explicit per-page automatic rerun option; keep the saved manual correction when the estimate is ambiguous. Persist a review flag and display it in the review queue and editor. Source is unchanged.
- Native synthetic smoke checks a known curved multi-line fixture, blank rejection and rejection of already corrected lines. This is not general automatic dewarping, binding-dependent asymmetric warps or real-book OCR accuracy. Native verification pending.


## Coordinated safe resume and script evidence

- Preflight existing page records on whole-book resume; reject malformed identity/layout and unsafe record or preview paths. Recover a missing original preview by rendering the retained source without rewriting OCR, reviewed text, layout or edit history. Resume progress counts restored pages; existing processed previews are not repaired by this operation. This is not arbitrary crash recovery or concurrency protection.
- Share exact page-record identity/layout validation across page retrieval, search and review queue. Persist conservative Arabic/Latin/mixed/uncertain script evidence based on recognized words and display it in both UI languages. Script evidence is descriptive and does not automatically change the recognition language; general language identification remains open.
- Add native regressions for missing-preview recovery preserving the record, malformed fractional page identity refusal and script classification boundaries. Static verification pending native CI.


## Automatic bilingual recognition priority

- Add an opt-in automatic language priority for new PDF/photo/ZIP book projects and explicit page reruns. A bounded local Tesseract OSD script report may prioritize Arabic before English; both models stay active. Ambiguous, missing or duplicate script fields fall back to the established English-first bilingual order. Save the actual model order and automatic mode on each page; preserve manual overrides on reruns. Existing project settings persist through resume. Both language files are required. This is script-based model ordering, not general language identification or a measured accuracy improvement.
- Add bilingual controls and effective-order feedback, plus native parser fixtures for clear Arabic, Latin, low confidence and contradictory reports. Source checks performed; native and real-book validation pending.


## Conservative illustration proposals and CI continuity

- Add an explicit read-only illustration proposal tool for original, unprocessed OCR pages with matching raster dimensions. Use a bounded preview, exclude recognized text and saved crops, and require a dense connected region with minimum size and fill ratio. Show at most four candidate rectangles in the existing crop editor; only the existing explicit Add action persists a crop. No automatic classification of diagrams, handwriting, equations or sparse line art; processed-coordinate mapping is intentionally unsupported.
- Add bilingual UI and synthetic native checks for a dense region, already-retained crop, missing OCR coordinates and blank rejection. Source and reviewed text remain unchanged. Native and real-book verification pending.
- Stop cancelling running CI when a new revision arrives. GitHub may supersede queued pending runs; the current useful native verification can finish. Keep all acceptance gates. Earlier 49515502715 Windows job was cancelled by a later push; source audit and Android build passed but are not evidence of full acceptance.


## Windows regression repair and ordered raster export

- Windows CI 49516654299 and 49517102008 both stopped at BOOK_SMOKE_ENHANCEMENT. A stale native assertion still required filter ID 4 to be invalid after that ID became the supported contrast filter. Assert invalid ID 6 and negative ID instead, without removing the positive contrast/color checks. Native re-verification required; the assertion explains a definite failure, not necessarily every remaining failure.
- Add a real page-image ZIP export through existing atomic ZIP writing and the bilingual export-range interface. Preserve selected output order, optionally use the processed preview and grayscale, refuse unsafe/missing inputs, bound per-page decoded pixels and total compressed image data to 128 MiB, and retain originals and edits. Larger books can export ranges. This is raster export, not editable reconstruction.
- Correct automatic bilingual EPUB language metadata and require exact numeric manifest schema/page counts; reject symlink project roots. Native image ZIP roundtrip and independent package checks added. Native builds and remaining GOAL acceptance gates still open.


## Multiple independent ruled grids

- Scan bounded horizontal rules once, group compatible endpoints, split disconnected grids using outer vertical-edge continuity, and validate each candidate with the existing exact-cell geometry checks. Detect up to eight independent ruled and borderless tables combined, reject intersecting candidates and duplicate word assignments, and preserve text outside accepted tables. The detector remains conservative: arbitrary merged cells, side-by-side grids whose rules overlap vertically, irregular grids, and real-book accuracy are not established.
- Add a native synthetic test for two vertically separated tables with identical widths, preserving an intervening paragraph and every cell. Native verification pending. CI 49519217955 has passed the source audit, Android build and Windows bilingual OCR smoke and reached the 200-page benchmark at the time of development; the complete run result must still be checked.


## Coordinated publication features

- Add optional DOCX running headers, custom header text, header alignment, dynamic PAGE footer fields, footer alignment, custom starting page number, decimal/Roman page-number formats, HTML linked contents, HTML/EPUB original-source page labels, and explicit HTML/EPUB reading direction and publication language. Existing defaults remain off; EPUB spine reflects explicit direction. Header/footer require at least 12 mm margins. These are publication features, not original PDF structural editing or verified external-reader pagination.
- Bilingual options dialog, native export fixtures, independent package relationship/content-type/field and XHTML/EPUB assertions. Native/external reader verification pending. Previous commit cd9df2d passed all three CI jobs in 49520914025, including the 200-page synthetic benchmark and Android builds; physical-device and real-book acceptance remain open.


## Book-wide scan profiles and quality review

- Configurable initial filters, recognition segmentation, conservative symmetric bow proposals and optional image quality review. PDF, image, reviewed ZIP and direct ZIP paths share persisted project defaults; interrupted photo imports retain validated settings. New and appended pages inherit defaults; explicit per-page choices retain priority. Existing projects keep previous defaults. Original images are not modified.
- Bounded scan evidence includes percentile contrast, dark/white pixel proportions and dark edge proportions; flag possible faint, nearly blank, dark or dark-edged pages for human review. Display metrics and add flagged pages to review queue without claiming OCR accuracy. A near-blank page is not necessarily an error. Native regression fixtures cover profile validation, blank/dark image evidence and actual persisted default processing in PDF import; native CI pending. Full real-book evaluation and general dewarping remain open.


## Scoped proofreading and replacement preview

- Add literal whole-word search using Unicode letter/number/mark boundaries, case-sensitive or insensitive replacement, inclusive source-page range, reviewed-page protection, optional edited-layout protection, and read-only replacement planning with occurrence/page/skipped/risk counts. Preview binds the operation to a SHA-256 token over eligible saved records and options; execution rejects a stale preview. Revalidate records and serialized output size, preserve region/cell styles when exact, retain existing undo snapshots and reset review for changed pages. External concurrent modification during writes and disk errors are not an atomic whole-book transaction. Word matching is conservative, not linguistic segmentation.
- Bilingual preview workflow requires a nonempty matching preview before Apply; existing programmatic replacement defaults remain case-sensitive and unrestricted. Added native regression fixtures for scoped case-insensitive replacement, whole-word exclusions, read-only preview, stale token, review protection and undo. Static checks passed, native CI pending.


## Page workspace and review overview

- Add project-local page bookmarks, private notes, three review priorities, clearing notes, and independent storage keyed by stable source page index. Validate note fields, limits and manifest entries; never change OCR records or include notes in reconstructed exports. Retained source and append order remain unchanged.
- Add a bounded asynchronous overview covering at most 250 pages per visible range (500 maximum API request), previous/next ranges, nine status filters, priority-first sorting, source/output page mapping, separate missing/invalid/reviewed/flagged states, multiple review reasons, and range summary counts. Open a page or edit its memo from the overview; bilingual labels and plain-text note rendering. Counts describe the selected range, not full-book quality or OCR accuracy.
- Native smoke fixtures cover notes, clearing, validation, unchanged OCR record, bookmarks, excluded output position, invalid ranges and restoring export order. Static checks performed; native verification pending.


## Repeated margin analysis and reviewed semantic roles

- Bounded read-only analysis of top/bottom text regions across up to 250 source pages. Require valid geometry, body text, unique per-page candidate, and support on at least three distinct pages and half the eligible range. Repeated header/footer text and consistent Unicode decimal page-number sequences are separate suggestions. Skip stale layouts and previously tagged regions. Show up to 500 results.
- Add explicit manual header/footer/page-number/footnote roles, strict role validation, candidate navigation, and export-only omission of confirmed headers, footers and page numbers. Footnotes and untagged content remain intact; refuse a completely omitted page and do not apply omission to raster ZIP. Native fixtures cover repeated evidence, two-page rejection, tagging, selective TXT export, unchanged record and undo. Native and real-book checks pending; this is not automated footnote extraction.


## Import review and reversible ordering

- Natural sorting uses original archive entry names and normalizes Unicode decimal digits without changing display names. Track numbering gaps within folder/prefix groups, exact missing-number interval and repeated filename numbers. Long digit runs are ignored; hints describe the original inspected selection and do not prove a missing page. Add duplicate group identifiers, dimensions, file size and bounded image-quality hints. Reject repeated canonical paths, selections beyond 4 GiB and failed thumbnail decodes before import. Existing identical-content and perceptual-similarity detection retained.
- Add move-to-first/last, reverse, bounded ten-step selection/order undo, and restore original selection, with selected/original totals and detailed image evidence. No source files are modified or removed. Native synthetic fixtures cover Arabic decimal digits, archive-name ordering, collision/gap range, image metadata, duplicate identity and repeated-path rejection. Static checks passed; native and real-photo tests pending.


## Native Windows startup regression

- CI 49530180860 compiled Windows and Android, but native startup failed because the overview Dialog declared a custom property named result, which shadows a final Qt Dialog member. Rename it to overviewResults, and proactively rename the later margin dialog member to marginResults. Add an explicit static audit for this property collision. Do not relax native startup verification. New native run required.


## Extended scan enhancement and before/after evidence

- Four opt-in filters: bounded color-preserving shadow lift based on robust local background, local grayscale contrast for faint text, whitening only narrow nearly solid dark edge strips with a bright transition, and explicit negative-scan inversion. Preserve dimensions and original data; color modes preserve alpha and channel differences except clipping. No claim of automatic content-safe border removal or measured OCR improvement. Dark backgrounds and ambiguous edge strips are not treated as paper.
- Add bounded tile-based background variation, uneven illumination review flag, import hints, persisted original/processed quality evidence, and bilingual filter controls for whole-book defaults and per-page reruns. Existing IDs unchanged; update valid profile and runtime bounds to 0–9. Native fixtures cover gradients, alpha, faint text, narrow versus wide borders, invert roundtrip, invalid mode and processed evidence. Static checks passed; native CI and real-scans evaluation pending.


## Export readiness and verified PDF publication

- Add asynchronous read-only preflight over the selected output range, with counts for missing/invalid records, reviewed pages, empty text, low-confidence words, stale detected layout, geometry/quality flags, missing processed scans and figure-bearing pages. Show up to 100 navigable issue rows with source/output positions. Counts are not OCR accuracy or a conformance certificate. Optional strict review gate is rechecked during actual digital export, not just in UI. Reject fractional range and numbering values and non-boolean flags. Reject unsafe figure previews.
- Stage generated digital PDFs in a private temporary directory on the destination volume, reopen with Qt PDF, verify positive bounded page count and every page's expected physical dimensions, and copy through bounded atomic QSaveFile publication. Existing output is retained on validation failure. This verifies basic readability and geometry, not PDF/A or exact text fidelity. Native regression fixture checks preflight range mapping, nonmutation, strict reviewed gate and invalid options; existing digital PDF smoke checks exercise publication. Native CI pending.


## Editable table publication and appearance

- Add ten persistent optional table appearance fields: percentage width, cell font size, horizontal/vertical alignment, header/body/alternating-row background, text color, border color, and border thickness. Strict types/ranges and hex-color validation; existing defaults retained. Bilingual scrollable table editor. Apply to actual DOCX table properties and cells, HTML/EPUB CSS, and Qt document table rendering for PDF/ODT. Monochrome export removes colored table fills and sets text/borders black without changing saved styles. External reader pagination and ODT vertical-alignment fidelity remain unverified.
- Add invalid-style native fixtures and independent DOCX/XHTML tests of width, font, colors, border size and alignment. Static checks performed; new native CI pending. Previous enhancement build passed source and Android and reached 200-page Windows benchmark at time of development.


## Booklet imposition and physical printing controls

- Pure validated page-plan generator shared by preview and printing: booklet front/back imposition, left/right binding, automatic blank slots, independent 4/8/16/32-page signatures, manual front/back passes, odd/even source-page selection and reverse ordinary order. Bounded inputs and deterministic ordering; blank slots remain blank. Native fixtures exercise exact plans, selected range, partial groups, RTL and invalid settings.
- Implement printer-reported duplex modes, short-edge booklet duplex, fit-to-printable-area, grayscale conversion, adjustable center gutter, landscape booklet layout, bounded two-slot raster rendering and collated-copy padding for software copies. Display side/blank counts and manual-refeed warnings. Printing still rasterizes the selected PDF page for the existing desktop printer path, not a structural PDF edit. Android retains existing unavailable system-printing state. Physical duplex orientation and actual printer output require device testing.
- Fix the localization regression in CI 49534503742 by translating table color placeholders instead of exempting them from audit. Prior enhancement CI 49532437322 completed successfully in all three jobs. Native verification of the new changes pending.


## Verified local project backups

- Implement independent reopenable project snapshots, including active retained PDF, committed page records and previews, current processed images, dictionary, metadata, page order, notes, and indexed original/appended photos. Use an explicit allowlist of project files, not unrelated exports or obsolete versions; old external-source-only projects must retain a local source first. Missing unprocessed pages are allowed; damaged committed records fail the audit. Bounded 32 GiB/30,000 file inventory, free-space check, symlink and nested-destination rejection, streaming 1 MiB copies, source recheck, staged SHA-256 verification, and unique directory publication without overwrite. Cancelled/failed staging is cleaned by QTemporaryDir during normal execution; sudden process/power failure can leave staging directories. Not a transaction against external concurrent writers or a tamper-proof signature.
- Add independent checksum/integrity verification, file-step progress and cancellation, bilingual backup/verify/open-copy interface. Edits to a backup invalidate its original snapshot checksums; verify before editing. Initial and final audit phases are not immediately cancellable. Native tests exercise independent project copy, unchanged source records, valid hashes, rejected self-copy/cancel, and detecting changes to copy. Previous CI 49536470977 succeeded in all three jobs, including Windows native smoke and Android APK builds. New native tests pending; physical device and real-book acceptance remain open.


## Conservative three- and four-column reading-order proposals

- Extend explicit reading-order proposals to up to four horizontally separated columns, require at least two regions per column and pairwise vertical overlap, reject isolated groups, preserve all region metadata and allow RTL/LTR order. Existing full-width heading restrictions remain. No automatic application or real-book accuracy claim.
- Add native smoke fixtures for three/four columns in both directions, count preservation and isolated-group refusal. Native verification pending.


## Archive import validation and cleanup hardening

- Reject symlink archive sources, non-roundtripping UTF-8 names, trailing-dot/space components, DEL controls and inconsistent file/directory metadata. Require detected image format to match the filename (known aliases allowed). Decode each bounded image before accepting it rather than trusting its header; the application image allocation limit still applies. This adds validation time and intentionally rejects mislabeled or damaged images. Reject duplicate or empty staged-path inventories.
- Add eight synthetic negative ZIP fixtures covering mismatched format, truncation, case and Unicode collisions, ambiguous path components and rollback after a valid first page; verify rejected paths and provenance are cleared. Native verification pending.


## Side-by-side ruled table reconstruction

- Collect disjoint horizontal rules on each bounded scan row, merge thickness by matching endpoints, sort candidates by vertical position and retain the existing global rule/table budget. Lower minimum horizontal run width conservatively for independent narrow tables; existing grid connectivity, intersections and word ownership checks still apply. Side-by-side and vertically separated ruled grids can be proposed independently; irregular and merged cells remain unsupported.
- Add native positive side-by-side grid fixture and damaged-edge negative fixture with preservation of all eight OCR words. Native verification pending. Archive validation now explicitly sniffs image content independent of the filename extension.


## Independent local OCR accuracy evaluation

- Add a standard-library Python evaluator for explicitly transcribed 1-based source page indices, reading originalText (not human-edited text) and reporting micro-averaged CER/WER, raw error counts, per-page counts, missing/empty pages, sample coverage and optional acceptance thresholds. Normalize NFKC, case and whitespace while retaining diacritics and punctuation. The tool measures Unicode code points and whitespace-delimited words, not grapheme clusters or linguistic segmentation. Reject malformed identity, duplicates, invalid/oversized inputs and excessive comparison work; missing pages count as deletions and fail the gate. No text or paths are emitted in results. Run on a local project only; do not publish private references.
- Example: python tests/score_book_ocr.py /local/book /local/reference.json --max-cer 0.15 --max-wer 0.25. Reference format: {"1":"human transcription of source page 1","5":"human transcription of source page 5"}. Exit 0 means complete selected sample and thresholds satisfied, 1 means failed gate, 2 invalid input. Thresholds are user-selected, not established production accuracy. Run python tests/test_score_book_ocr.py for synthetic regression tests. Real-book samples and device results remain required.
- CI 49544712740 passed all jobs for da08ecb; subsequent 49545853890 source audit and Android passed, Windows pending at development time. Do not attribute those results to this revision.


## Append reviewed ZIP archives and image folders to an existing book

- Add folder and ZIP append choices in the existing book editor. Reuse the import review for ordering, duplicate hints, exclusions and spread direction. Reviewed archive append verifies exact staged selection, retains the temporary archive extraction until immutable photo copies are committed, and preserves original archive entry names in batch provenance. Closing or cancelling review releases staging. Existing image append remains unchanged for direct selections.
- Reuse validated qpdf merge, atomic manifest publication, preserved existing page records, retained photo integrity and recognition of only missing pages. Add synchronous ZIP append for native smoke and automated workflows. Native fixture checks missing archive nonmutation, successful append, unchanged edited page, new page recognition and original entry name. Bilingual labels parsed successfully; native verification pending. This is not scanner/camera integration or arbitrary concurrent editing.


## Inline formatting of selected reconstructed text

- Store bounded, sorted disjoint UTF-16 ranges on non-table regions with additive bold, italic, underline and strike styles. Reject invalid offsets, overlaps, surrogate splits, line breaks and unknown fields. Selection controls in the bilingual layout editor, persisted through layout save and revision history. Text changes explicitly clear affected ranges rather than applying stale offsets. Whole-book replacement reports inline style loss as layout risk and respects layout protection.
- Generate real OOXML runs, XHTML/EPUB spans and Qt document fragments for ODT/digital PDF; retain all text and existing paragraph styling. Plain text remains unchanged. The editor shows plain text with range count, not a WYSIWYG preview. No arbitrary inline font/color, overlapping ranges, grapheme segmentation or original PDF structural text editing claim.
- Native fixtures cover range validation, five exports and replacement/undo; package assertions inspect selected Word and XHTML runs. Bilingual JSON parsed; native verification pending.


## Preserve unaffected inline emphasis and repair release audit

- CI 49549790939 stopped before builds: Arabic localization audit rejected the untranslated ZIP label in the append menu. Translate the label; keep the audit unchanged. Verify catalog parity and absence of disallowed Latin UI words against the same expression in this change.
- Shared bounded UTF-16 remapper preserves formatting in unchanged prefix/suffix ranges and shifts offsets after insertions/deletions. Changed/ambiguous spans are removed with feedback; replacement preview reports lost formatting and keep-layout policy protects it. Explicitly reset inline editor state when switching regions. Add native remapping cases. This is conservative range mapping, not general semantic style transfer.
- Add independent OCR scoring unit tests to the existing source CI gate; native and full CI results pending. No structural PDF or Android OCR acceptance claim.


## Android content URI book input staging

- Recognize user-selected content URIs for individual images and ZIP files using the platform QFile provider, then stream bounded copies into private temporary staging. Reject duplicate URIs, unknown image formats, oversized dimensions/streams, empty or unreadable files. Use generated selection-order names rather than persisting opaque document identifiers. Reuse staged selection validation, existing image review and append/new-book paths, with temporary ownership retained through import. Cancel or failed review releases staging. Local desktop file selection remains direct.
- Shared atomic bounded stream helper rejects existing destinations, cancellation, empty input and byte-limit overruns. Native smoke exercises copy, refusal, cancellation, cleanup and byte identity. This does not implement Android camera acquisition, SAF folder trees/destination exports or a bundled Android OCR engine; actual content-provider behavior requires device testing.
- Previous CI 49550164244 passed source audit; Windows and Android jobs in progress at development time. Native results for this revision pending.


## Provider-independent editable book preparation and local Android projects

- Explicit existing-PDF-text/manual-transcription mode works without an external OCR executable. Extract existing PDF text via Qt PDF; scanned pages remain empty for manual editing. Preserve original text, user-edited layout and revision history through geometry-only reprocessing; never invent OCR words, confidence scores or automatic language/orientation. Use existing scan correction, retention, editing and export infrastructure. Bilingual mode labels distinguish this from optical recognition.
- Stage selected PDF content URIs in private bounded temporary storage. Add app-local project creation and bounded existing-project picker on Android, including pending-photo recovery. Native folder dialogs remain on desktop. New project folders are retained locally and app removal may delete them; no SAF destination integration or camera capture claim.
- Add synthetic native real-text PDF and image-only transcription cases, confidence absence and edit preservation after rotation. Catalog parity checked; native CI and Android runtime pending. Local OCR for scanned Android images, structural PDF edits, external SAF exports and real-book acceptance remain open.


## Complete provider-independent geometry, append and Android document export paths

- Permit geometry-only image correction in existing-text/manual mode without Tesseract. Hide optical recognition settings in that mode and disallow automatic OCR-based orientation. Preserve text and layout during correction. Permit qpdf-backed append without Tesseract for explicitly embedded-text projects, with retained existing edits and source records; qpdf is still required for merging. Stage user-selected PDF content URIs before append.
- Export to an explicitly selected external content URI by creating the full validated document locally first, then performing bounded exact-length stream copy and byte-for-byte readback verification. Local projects stay intact. Android SAF replacement is not atomic; a failed provider write may leave an incomplete external destination, explicitly warn and prefer a new destination. Providers that disallow readback will report failure rather than falsely claim verification.
- Add stream identity, short-input and changed-byte assertions, manual TXT export and conditional qpdf append test. Catalog parity and Latin-word check passed. CI 49550164244 passed source, Android build and Windows native tests for revision 74d8dac only. Both later Android workflows require new native and physical-device acceptance; no OCR engine or structural PDF completion claim.


## Ten-commit regression, resource and privacy batch

- Fix CI 49551737074 Android compile error: duplicated local variable `bytes` in batch image smoke. Scope staging fixture independently. Prior build failed before runtime tests.
- Exact/bounded copies tolerate short writes and reject invalid lengths; mixed local/SAF input uses a combined 4 GiB budget and refuses symlinks. Limit accumulated provider stdout/stderr to 64 MiB per channel. OCR TSV validates positive grouping IDs, word size/count and cancellation. Layout validates integral coordinates before QRect construction. Project JSON requires a regular non-symlink file and bounded complete read.
- Non-OCR pages appear in review until explicitly reviewed; OCR evaluator rejects existing-text/manual projects and limits aggregate comparison work. Add malformed geometry, manual review and evaluation regression fixtures. Android manifest disables automatic app backup for private local projects; explicit project backups remain supported, Android device-to-device behavior may vary. Existing projects are not deleted by this setting.
- Native build/tests pending. No claim of scanned-image Android OCR, structural PDF editing, real-device acceptance or final GOAL completion.


## Ten-commit editor and reconstruction integrity batch

- Repair source gate failure in CI 49553218708 by using default-free integer conversion after validating JSON value types and exact integer equality; no audit exclusions. Earlier native builds failed on the duplicate smoke fixture variable, already scoped in the previous batch.
- Preserve review and undo state on identical explicit layout saves; reject empty structure saves, keep unverified non-OCR pages in overview and include missing original previews in review. Preserve paragraph and unaffected inline emphasis when a single explicitly edited text region is changed in plain text. Multi-region and table plain edits still fall back to plain layout. Refresh saved page state; allow selected inline emphasis toggle-off.
- Compare the exact normalized whitespace-delimited token inventory before accepting automatic structured reconstruction or opening it for editing. Permits reading-order changes but refuses omitted/duplicated tokens. Fall back to full source text when inventory differs, flag stale layout in export preflight; reviewed manual structure remains authoritative. This conservative comparison is not proof of correct reading order or linguistic accuracy.
- Add smoke checks for reordered/duplicated/missing token inventories and unchanged layout save, review preservation, empty layout rejection and inline remapping. Native verification still pending; structural PDF editing and local scanned-image Android OCR remain unimplemented.


## Structural page selection (ten-commit batch)

- Add a bounded page-plan parser for distinct one-based pages, ascending/descending inclusive ranges, Arabic digits and comma. Up to 2,000 selected pages; input PDF up to 100,000 pages and 8 GiB. Validate the plan before invoking local qpdf, with no shell interpolation. The new structural page-selection feature creates a new PDF from original page objects rather than rasterizing, permits extraction/reordering, validates qpdf clean check, page count, page sizes and searchable text against selected source pages. Stage and atomically publish desktop output; refuse same source and symlinks. Content URI input/output staging and readback are supported when a functioning qpdf provider exists; external destination replacement is not atomic. Cancellation applies before publication; once copying to external provider begins it is not interruptible.
- Bilingual UI previews exact order (first 40 entries plus total), guards against unsaved changes/document switches, and exposes cancellation. New structuralPageSelection capability is provider-dependent. Document-level outlines, forms, attachments, signatures and other metadata are not guaranteed; arbitrary original PDF text/object editing remains false. No Android qpdf bundling or physical-device test claim.
- Add parser regressions and a native qpdf fixture with three unique searchable pages, reordering/extraction, invalid selection rejection, source and prior output digest preservation. Existing CI 49555961082 passed source, Windows and Android build for de05358 only; these new commits require fresh native verification.


## Verified PDF tool publication (ten-commit batch)

- Add shared local staged rewrite and atomic QSaveFile publication. Optimize and linearize now require qpdf clean output and Qt-readable page count, dimensions and normalized extracted text equality. Repair tolerates qpdf warning exit only for a candidate that passes an independent clean check; if original cannot be opened, equivalence cannot be proven. Decrypt verifies against password-opened original. Source/target same-path and symlink checks, 8 GiB limits. These are structural rewrite checks, not full visual/form/signature preservation proof. Existing password invocation behavior is unchanged.
- Flatten stages a raster-only PDF, validates page count and absence of selectable text before publication, and refuses source overwrite. Batch optimization preflights duplicate names and existing targets; completed verified files remain if a later file fails. Split stages all parts, checks qpdf, verifies page count/sequence/dimensions/text, refuses existing names, and publishes with same-volume renames; best-effort rollback on publication failure (not a filesystem-wide atomic transaction).
- Searchable OCR PDF stages and checks each generated single page and final merged output before publication; removes intermediate scan images and bounds candidate bytes. This verifies structure and page count, not OCR accuracy. New saved-source UI guards and bilingual partial-batch message. Native tests for rewrite, invalid input preserving existing output, flatten without text and split output collision/sequence are added. The previous CI result for 43ac90f was not confirmed when preparing this batch. Current native tests pending; local Android OCR and arbitrary content-stream text editing remain open.


## Hybrid searchable PDF generation (ten-commit batch)

- Add opt-in hybrid mode, keeping every page with extractable nonempty text as original page objects and recognizing other pages using the installed OCR provider. Preserve original order; verify retained pages' normalized text and dimensions both before and after merging. All-text input needs qpdf but not Tesseract. Existing full-OCR mode remains default. Hybrid currently refuses a nonempty supplied password. Any text triggers retention; mixed image/text pages may retain unrecognized image text. No claim of document-level form, outline, signature or attachment preservation.
- Bound render geometry before conversion, cancel local OCR/merge before publication, and show progress and counts. Existing atomic output protection retained. Add bilingual option and native all-text, cancellation and mixed-page regression cases. Previous revision 6715bfc passed source, Windows and Android build in CI 49561388850. These new changes require fresh tests. Android local scanned-image OCR and arbitrary original PDF text editing remain open.


## Read-only scan filter preview and sparse-text diagnostics (ten-commit batch)

- Scan-quality sampling no longer upscales small images or counts transparent pixels as black ink. Add 1st–99th percentile contrast and mean adjacent-pixel intensity difference (stored in hundredths); reduce false low-contrast flags on sparse dark text. These are visual diagnostics, not an OCR confidence or sharpness certification.
- Add bounded in-memory before/after filter preview of a validated original page PNG, up to 640 pixels per side, with no persistent image or project write. Preview one of the existing ten enhancement modes and show contrast/illumination metrics, unchanged result, and explicit display failure. The existing rerun dialog remains the only application path. Reduced original preview omits crop/rotation/deskew and can differ from full-resolution result. Data URLs are cleared when the dialog closes; no remote requests or automatic OCR.
- Add native fixtures for sparse and transparent scans, PNG preview decoding, pixel/dimension preservation, invalid mode/page, and unchanged project inventory and digests. Prior hybrid OCR CI 49576660146 was not confirmed when preparing this batch. Native/UI device verification remains pending; local Android optical recognition and arbitrary original PDF text editing remain open.


## OCR evaluation sample coverage and outlier gates

- Bound JSON reads even if files grow after preflight, reject non-finite JSON constants, surrogate code points and Boolean schema values. This is local defensive validation, not protection against a concurrent malicious filesystem writer.
- Exact Levenshtein scoring trims shared prefixes and suffixes before bounded dynamic programming, including aggregate work accounting; preserves CER/WER and diacritics. No recognition-engine changes.
- Report explicit reference coverage and per-page error rates, worst-page CER/WER and individual pass/fail checks. Optional minimum sample size/coverage and maximum individual-page error rates prevent a good micro average from masking inadequate samples or outliers. Error rates may exceed 1 due to insertions; thresholds must be finite and nonnegative.
- Example: python tests/score_book_ocr.py /local/project /local/reference.json --min-reference-pages 30 --min-reference-coverage 0.15 --max-cer 0.15 --max-wer 0.25 --max-page-cer 0.35. Example thresholds are illustrative, not production acceptance claims.
- Three new extended synthetic test methods pass locally (including 961 exact-distance comparisons and CLI gates); added to the existing source CI step. Real-book transcription, native Windows/Android tests and physical-device acceptance remain outstanding.


## Paired local OCR quality regression evaluation

- Compare distinct OCR projects on the exact same human reference. Require matching recorded source SHA-256 and page count; this is not independent verification of source bytes or OCR engine identity. Report aggregate changes and improved, unchanged and regressed page counts without printing private text or paths.
- Example: python tests/compare_book_ocr.py /local/baseline /local/candidate /local/reference.json --no-page-regressions. Exit 0 requires both complete samples and no aggregate CER/WER regression, optionally no page regression. Exit 1 means a failed comparison, 2 invalid input.
- Synthetic paired English/Arabic tests pass locally, including missing pages, distinct identity and aggregate improvement masking individual-page regression; existing CI now runs them. No real engine benchmark or physical device acceptance claim.


## Independent read-only local project checks

- Add a standard-library Python diagnostic for retained PDF SHA-256, manifest page order, record identity, review counts and original/processed PNG header dimensions. Optionally check indexed backup file hashes with bounded streaming and relative-path validation. Reports counts and source page indices, not private text or paths.
- Run python tests/audit_book_project.py /local/project [--backup]. Exit 0 means the limited checks passed, 1 issues detected, 2 invalid input. Intended for completed local projects; partial projects and external-only sources fail the completeness check. PNG header checks are not full decoding, page records are not full native layout validation, and indexed-file checks do not prove a complete backup inventory or authenticity. Use native audit and backup verification as well.
- Two synthetic test methods passed locally; added to existing source CI. No native build or actual book acceptance claimed for this revision.

- Correct diagnostic compatibility with empty processedFile and absent legacy clean preview; reject invalid explicit sourceVersion. Two local tests passed.

- Upgrade independent preview check to bounded chunk CRC, dimension and termination checks, not full pixel decoding. Three local tests passed.

- Harden diagnostic backup path checks against reserved Windows devices, DEL and normalized Unicode/case collisions. Three local tests passed.

- Cross-check backup index against active source, page records and original/appended photo inventories, rejecting omissions and unexpected indexed files. Three local tests passed. Still not a cryptographic authenticity proof.

- Add bounded review queue, excluded output pages and opt-in --require-reviewed / --require-all-exported gates. Three local tests passed, including CLI failure policy.

- Add independent synthetic benchmark report validation: exact page counts, checkpoint retention, CER/WER, optional sampled app-memory and OCR-time budgets. One local unit test passed; device-wide memory is not measured.

- Add paired same-fixture benchmark comparison with configurable slowdown and memory growth thresholds and no OCR-accuracy regression; one local unit test passed. Comparable hardware remains a manual prerequisite.

- Add bounded independent archive/XML checks of DOCX, ODT and EPUB, required parts, editable text and table cells; one synthetic unit test passed. This is not full format conformance or Office/reader interoperability certification.

- Add combined limited local acceptance report integrating source/project checks, reference OCR coverage and accuracy, editable package checks, optional backup and 200-page benchmark evidence. All seven active new diagnostic unit tests passed locally; no final GOAL completion, Windows/Android runtime, real-book performance, or export text-equivalence claim.

## Batch 59: original photo mapping and inventory verification

- Reuse a stricter original-photo verifier for interrupted-import recovery and project audit. Check exact generated filenames, SHA-256, byte lengths, spread settings, contiguous source-page mapping, image dimensions and absence of unexpected directory entries.
- Report original photo count and the number of source pages covered. Appended PDF-only pages remain valid and need not have photo originals.
- Native smoke now checks the source-page mapping and rejects a modified original. Windows/Android CI required.

## Batch 60: protect edited page records during explicit re-recognition

- Validate an existing record before every recognition path, including an explicit page re-read. Refuse to overwrite a malformed record or a symlink and provide a protective error.
- Extend the native smoke fixture to prove the malformed record remains byte-for-byte unchanged when explicit re-recognition is attempted, and that resume restores a missing original preview without changing the saved corrected JSON/text.
- Native Windows and Android CI required; no runtime result claimed by this commit.

## Batch 61: strict appended-photo archive integrity

- Validate appended photo index spread mode, exact numeric page offsets/counts, and the complete directory inventory. Reject extra files, symlinks, malformed fractional page mappings and invalid spread metadata rather than silently ignoring them.
- Add native smoke coverage that creates an unindexed file inside a published append batch, verifies project audit rejects it, removes it and verifies the batch becomes valid again.
- Native Windows/Android CI required.

## Batch 62: detect orphaned appended-photo batches

- Compare every reserved `photos-XXXXXX` project directory against the batch IDs in the manifest. An unindexed directory is reported as invalid instead of being silently omitted from audit and backup.
- Preserve the distinction between temporary hidden staging folders and published batch names. Native smoke creates and removes a synthetic orphan and verifies audit rejects and then accepts the project.
- Native Windows/Android CI required.

## Batch 63: append preflight protects retained photo evidence

- Before merging a new PDF/photo batch, verify all previously indexed appended-photo batches and any retained original-photo collection. Reject corrupted hashes, invalid page mappings, orphaned directories and unexpected batch files before publishing a new source version.
- Native smoke tampers with an existing append photo, attempts another append, and verifies the source manifest remains unchanged before restoring the fixture.
- Native Windows/Android CI required.

## Batch 64: verify every page in an appended PDF merge

- Verify the merged candidate against both inputs before publishing the new source version: every original page and every appended page must retain its point dimensions and normalized selectable text in the exact output order. Bound aggregate extracted text to 64 MiB and reject any mismatch.
- Extend the native append smoke to reopen the committed source and independently compare the original and appended page ranges.
- This does not prove visual equivalence for scanned/image-only content, metadata, forms, signatures or attachments. Native Windows/Android CI required.

## Batch 65: detect truncated preview image streams

- Strengthen the native read-only project audit from header-only image checks to bounded preview decoding (maximum 512 pixels per side) for original and processed page previews. A valid PNG header with a truncated compressed stream is now invalid.
- Extend the native fixture to truncate a real preview while retaining its header, assert the audit detects it, restore the exact bytes and assert the project passes again.
- This checks decoder readability, not visual quality or OCR accuracy. Native Windows/Android CI required.

## Batch 66: decode retained originals and verify recorded spread mapping

- Verify each retained original photo by decoding it under the existing 64-megapixel cap, applying the same EXIF transform as import, and recomputing whether the selected spread mode produces one or two pages. Reject stale or altered page mappings even when the file size and SHA-256 index have been updated together.
- Extend native fixtures to reject a changed spread mode and a truncated photo whose index has been recomputed, then restore and revalidate the exact originals.
- Decoding is sequential and bounded to one source image at a time; peak memory depends on the accepted image dimensions. Native Windows/Android CI required.

## Batch 67: export preflight decodes original and processed previews

- Make export readiness verify actual bounded decoding of both the original page preview and any explicitly selected processed preview, rather than treating a valid filename/header as proof of readable image content.
- Native smoke creates a correctly named processed preview, truncates its compressed stream while preserving its PNG header, verifies `processedMissing` is reported, then restores the image and page record.
- The preview is downscaled to at most 512 pixels per side for the preflight check; this is not a visual-quality assessment. Native Windows/Android CI required.

## Batch 68: report appended photo coverage in the integrity audit

- Add a validated summary of appended photo batch count, retained original-photo count and source pages covered to the project audit result. Show the coverage in Arabic and English instead of a generic verified label.
- Native smoke checks that one appended image reports one batch, one original and the exact page coverage; invalid batches do not produce trusted counts.
- This is inventory coverage, not OCR quality or completeness of the whole book. Native Windows/Android CI required.


## Batch 69: allow only the active photo-append staging directory

- Diagnose the Windows append failure: `appendBookImages` created its `photos-XXXXXX` temporary directory inside the project before `appendBookPdfInternal` ran the strict orphan-batch audit. The audit correctly treated that not-yet-indexed directory as an orphan, so every valid photo append was rejected before PDF publication.
- Validate all previously published batches before creating the staging directory. During the shared PDF append path, skip the duplicate orphan scan only when a photo-stage object is supplied; the candidate manifest then validates the exact staged batch, index digest, page mapping and full directory inventory before publication. Ordinary PDF append still performs the full orphan scan.
- Extend Windows native book smoke to prove a pre-existing orphan blocks append without changing the manifest, then prove a valid image append succeeds after removing the orphan. Existing missing-image and tamper/inventory checks remain enabled.
- Windows/Android native CI must verify this fix. No real-book OCR accuracy, physical Android OCR, general dewarping or structural PDF text-editing claim is implied.
