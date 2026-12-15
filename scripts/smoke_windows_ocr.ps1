param([Parameter(Mandatory = $true)][string]$InstalledExe)
$ErrorActionPreference = 'Stop'
$InstalledExe = (Resolve-Path -LiteralPath $InstalledExe).Path

$fixtureDir = Join-Path $env:RUNNER_TEMP ([Guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $fixtureDir | Out-Null
$log = Join-Path $env:LOCALAPPDATA 'MaenPDF\MaenPDF\logs\maenpdf.log'
$oldPath = $env:PATH
try {
    # Do not let MSYS2 or system-wide OCR installations supply missing files.
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $appDir = Split-Path -Parent $InstalledExe
    $tesseract = Join-Path $appDir 'tools/tesseract/tesseract.exe'
    $qpdf = Join-Path $appDir 'tools/qpdf/qpdf.exe'
    $tessdata = Join-Path $appDir 'tools/tesseract/tessdata'
    $languages = & $tesseract --list-langs --tessdata-dir $tessdata
    if ($LASTEXITCODE -ne 0 -or $languages -notcontains 'eng' -or $languages -notcontains 'ara') {
        throw "Bundled Tesseract could not load Arabic and English (exit $LASTEXITCODE)"
    }
    & $qpdf --version
    if ($LASTEXITCODE -ne 0) { throw "Bundled qpdf could not start (exit $LASTEXITCODE)" }
    # Keep the Windows app's normal environment. Direct checks above prove
    # the provider executables can start with only the system PATH.
    $env:PATH = $oldPath
    $inputPdf = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../tests/fixtures/ocr-bilingual-scan.pdf')).Path
    # Isolate qpdf merge/check of the known synthetic fixture so a native
    # append failure can be distinguished from provider failures.
    $appendCopy = Join-Path $fixtureDir 'append-copy.pdf'
    Copy-Item -LiteralPath $inputPdf -Destination $appendCopy
    $appendProbe = Join-Path $fixtureDir 'append-probe.pdf'
    & $qpdf --empty --pages $appendCopy '1-z' $inputPdf '1-z' -- $appendProbe
    $mergeExit = $LASTEXITCODE
    Write-Host "Synthetic append merge exit: $mergeExit"
    if ($mergeExit -notin @(0,3)) { throw "Synthetic qpdf merge failed ($mergeExit)" }
    & $qpdf --check $appendProbe
    if ($LASTEXITCODE -ne 0) { throw "Synthetic merged PDF did not pass strict qpdf check ($LASTEXITCODE)" }
    $outputPdf = Join-Path $fixtureDir 'searchable.pdf'
    $arguments = @('--ocr-smoke', ('"{0}"' -f $inputPdf), ('"{0}"' -f $outputPdf))
    $stdout = Join-Path $fixtureDir 'stdout.log'
    $stderr = Join-Path $fixtureDir 'stderr.log'
    $process = Start-Process -FilePath $InstalledExe -ArgumentList $arguments -PassThru `
        -WorkingDirectory $appDir -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if (!$process.WaitForExit(120000)) {
        Stop-Process -Id $process.Id -Force
        throw 'Bundled OCR timed out'
    }
    if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $outputPdf)) {
        throw "Bundled bilingual OCR failed with exit code $($process.ExitCode)"
    }
    $batch = Start-Process -FilePath $InstalledExe -ArgumentList @('--batch-images-smoke') -PassThru `
        -WorkingDirectory $appDir
    if (!$batch.WaitForExit(120000)) {
        Stop-Process -Id $batch.Id -Force
        throw '200-image import smoke test timed out'
    }
    if ($batch.ExitCode -ne 0) {
        throw "200-image import/atomic failure smoke test failed with exit code $($batch.ExitCode)"
    }
    $archives = Join-Path $fixtureDir 'archives'
    python (Join-Path $PSScriptRoot '../tests/create_book_archive_fixtures.py') $archives
    if ($LASTEXITCODE -ne 0) { throw 'Archive fixture generation failed' }
    $archiveArgs = @('--book-archive-smoke')
    foreach ($name in @('valid.zip', 'traversal.zip', 'bomb.zip', 'symlink.zip', 'badcrc.zip', 'oversized.zip')) {
        $archiveArgs += ('"{0}"' -f (Join-Path $archives $name))
    }
    $archiveTest = Start-Process -FilePath $InstalledExe -ArgumentList $archiveArgs -PassThru -WorkingDirectory $appDir
    if (!$archiveTest.WaitForExit(120000)) {
        Stop-Process -Id $archiveTest.Id -Force
        throw 'Book archive smoke timed out'
    }
    if ($archiveTest.ExitCode -ne 0) { throw "Book archive smoke failed with exit code $($archiveTest.ExitCode)" }
    $bookFolder = Join-Path $fixtureDir 'book'
    New-Item -ItemType Directory -Path $bookFolder | Out-Null
    $book = Start-Process -FilePath $InstalledExe -ArgumentList @('--book-smoke', ('"{0}"' -f $inputPdf), ('"{0}"' -f $bookFolder)) -PassThru -WorkingDirectory $appDir
    if (!$book.WaitForExit(180000)) {
        Stop-Process -Id $book.Id -Force
        throw 'Book recognition/edit/export smoke timed out'
    }
    if ($book.ExitCode -ne 0) { throw "Book smoke failed with exit code $($book.ExitCode)" }
    python -c "import zipfile,sys,xml.etree.ElementTree as E; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; d=E.fromstring(z.read('word/document.xml')); assert any(t.text=='MaenPDF edited text' for t in d.iter('{http://schemas.openxmlformats.org/wordprocessingml/2006/main}t')); assert len(list(d.iter('{http://schemas.openxmlformats.org/wordprocessingml/2006/main}tc')))==4" (Join-Path $bookFolder 'editable.docx')
    if ($LASTEXITCODE -ne 0) { throw 'Editable Word package verification failed' }
    python -c "import zipfile,sys,xml.etree.ElementTree as E; w='{http://schemas.openxmlformats.org/wordprocessingml/2006/main}'; z=zipfile.ZipFile(sys.argv[1]); d=E.fromstring(z.read('word/document.xml')); p=d.find('.//'+w+'pgSz'); m=d.find('.//'+w+'pgMar'); assert abs(int(p.get(w+'w'))-8391)<=1; assert abs(int(m.get(w+'left'))-680)<=1; assert not list(d.iter(w+'tbl'))" (Join-Path $bookFolder 'selected.docx')
    if ($LASTEXITCODE -ne 0) { throw 'Selected pages and Word paper settings verification failed' }
    python (Join-Path $PSScriptRoot '../tests/check_book_exports.py') $bookFolder
    if ($LASTEXITCODE -ne 0) { throw 'HTML/EPUB/ODT verification failed' }
    python (Join-Path $PSScriptRoot '../tests/check_book_figures.py') $bookFolder
    if ($LASTEXITCODE -ne 0) { throw 'Illustration export verification failed' }
} catch {
    Write-Host "::error::$($_.Exception.Message)"
    if (Test-Path -LiteralPath $log) {
        Get-Content -LiteralPath $log -Tail 12 | ForEach-Object {
            $message = $_.Replace('%', '%25').Replace("`r", '%0D').Replace("`n", '%0A')
            Write-Host "::error::$message"
        }
    }
    foreach ($stream in @($stdout, $stderr)) {
        if ($stream -and (Test-Path -LiteralPath $stream)) {
            Get-Content -LiteralPath $stream -Tail 10 | ForEach-Object {
                $message = $_.Replace('%', '%25')
                Write-Host "::error::$message"
            }
        }
    }
    throw
} finally {
    $env:PATH = $oldPath
    Remove-Item -LiteralPath $fixtureDir -Recurse -Force
}
