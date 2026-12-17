import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1500
    height: 920
    minimumWidth: 980
    minimumHeight: 650
    visible: true
    color: appSettings.darkMode ? "#111827" : "#eef1f5"
    title: (pdfDocument && pdfDocument.modified ? "• " : "") + displayDocumentTitle() + " — " + tx("app.window_title", [Qt.application.version])
    LayoutMirroring.enabled: i18n.rtl
    LayoutMirroring.childrenInherit: true

    Dialog {
        id: updateDialog
        title: tx("updater.title")
        modal: true
        anchors.centerIn: parent
        width: Math.min(430, win.width - 40)
        standardButtons: Dialog.Close
        ColumnLayout {
            anchors.fill: parent
            Label {
                text: updateManager.ready ? tx("updater.download_ready", [updateManager.version])
                     : (updateManager.available ? tx("updater.available", [updateManager.version]) : tx("updater.latest_installed"))
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label { text: tx(updateManager.status); wrapMode: Text.Wrap; Layout.fillWidth: true }
            ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: updateManager.progress; visible: updateManager.busy && updateManager.available }
            Button { text: tx("updater.download"); enabled: updateManager.available && !updateManager.busy && !updateManager.ready; onClicked: updateManager.download() }
            Button { text: tx("updater.install"); visible: updateManager.ready; onClicked: updateManager.install() }
            Button { text: tx("updater.releases"); onClicked: updateManager.openReleasePage() }
        }
    }
    Connections {
        target: updateManager
        function onUpdateFound() { updateDialog.open() }
    }

    property var pdfDocument: documentManager.currentDocument
    property real zoom: 0.74
    // Visual zoom updates immediately; renderZoom is committed after a short
    // idle interval so rapid Ctrl+/Ctrl-/wheel input cannot queue dozens of
    // expensive PDF renders and freeze the UI.
    property real renderZoom: 0.74
    property string tool: "select"
    property bool pdfFullScreenMode: false
    property int visibilityBeforePdfFullScreen: Window.Windowed
    property string selectedText: ""
    property var selectedTextRects: []
    property int selectedTextPage: -1
    property int selectedAnnotationPage: -1
    property string selectedAnnotationId: ""
    property var selectedAnnotationData: ({})
    property int selectedFormPage: -1
    property string selectedFormId: ""
    property var selectedFormData: ({})
    property int pendingActionPage: -1
    property string pendingActionTool: ""
    property var pendingActionRect: ({"x": 0, "y": 0, "w": 0, "h": 0})
    property color drawColor: "#2563eb"
    property real drawWidth: 3.0
    property real minInkStepPx: appSettings.lowMemoryMode ? 4.0 : 2.5
    property int drawOpacity: 100
    property color highlightColor: "#ffd54f"
    property int highlightOpacity: 42
    property real highlightPenWidth: 18.0
    readonly property var highlightColors: ["#fff176", "#ffb74d", "#81c784", "#64b5f6", "#ba68c8", "#f48fb1", "#4dd0e1"]
    property var customHighlightColors: []
    readonly property var availableHighlightColors: highlightColors.concat(customHighlightColors)
    property bool positioningPage: false
    property bool homeVisible: true
    property bool allowWindowClose: false
    property int pendingCloseTab: -1
    property string pendingAfterSave: ""
    property string passwordPath: ""
    property var compareResults: []
    property string toolReport: ""
    property var pendingImagePaths: []
    property string bookProgressText: ""
    property real bookProgressFraction: 0
    property string bookTimingText: ""
    property var bookInputImages: []
    property string bookInputArchive: ""
    property string bookInputMode: "pdf"
    property var providersState: pdfTools.providers
    property bool showSidebar: true
    property var documentProperties: ({})

    readonly property color panelColor: appSettings.darkMode ? "#1f2937" : "#ffffff"
    readonly property color subPanelColor: appSettings.darkMode ? "#18212f" : "#f8f9fb"
    readonly property color canvasColor: appSettings.darkMode ? "#0b1020" : "#d9dde3"
    readonly property color textColor: appSettings.darkMode ? "#f3f4f6" : "#172033"
    readonly property color mutedColor: appSettings.darkMode ? "#aeb8c8" : "#667085"
    readonly property color borderColor: appSettings.darkMode ? "#334155" : "#dce1e8"
    readonly property color accentColor: "#2864dc"
    readonly property color accentViolet: "#7c3aed"
    readonly property color accentCyan: "#0891b2"
    readonly property color accentEmerald: "#059669"
    readonly property color accentAmber: "#d97706"
    readonly property color accentRose: "#db2777"
    readonly property color pointerColor: "#2864dc"
    readonly property color textToolColor: "#7c3aed"
    readonly property color highlightToolColor: "#d97706"
    readonly property color drawToolColor: "#0891b2"
    readonly property color redactToolColor: "#dc2626"
    readonly property color cropToolColor: "#059669"

    palette.window: panelColor
    palette.windowText: textColor
    palette.button: panelColor
    palette.buttonText: textColor
    palette.highlight: accentColor
    palette.text: textColor
    palette.base: subPanelColor

    function tx(key, args) {
        var revisionDependency = i18n.revision
        var value = i18n.t(key)
        if (args) {
            for (var i = 0; i < args.length; ++i)
                value = value.replace("%" + (i + 1), args[i])
        }
        return value
    }

    function displayDocumentTitle() {
        if (!pdfDocument)
            return tx("document.untitled")
        return pdfDocument.filePath === "" ? tx("document.untitled") : pdfDocument.title
    }

    function translatedMessage(key, args) {
        var converted = []
        if (args) {
            for (var i = 0; i < args.length; ++i)
                converted.push(typeof args[i] === "number" ? i18n.number(args[i]) : args[i])
        }
        return tx(key, converted)
    }

    function addCustomHighlightColor(value) {
        var normalized = value.toString().toLowerCase()
        var colors = customHighlightColors.slice(0)
        for (var i = 0; i < colors.length; ++i) {
            if (colors[i].toLowerCase() === normalized) {
                highlightColor = colors[i]
                return
            }
        }
        colors.push(normalized)
        customHighlightColors = colors
        highlightColor = normalized
    }

    function showToast(key, args) {
        toast.text = translatedMessage(key, args || [])
        toast.open()
    }

    function fitWidth() {
        if (!pdfDocument || !documentView)
            return
        var w = pdfDocument.pages.pageWidth(pdfDocument.currentPage)
        setZoom(Math.max(0.12, Math.min(3.0, (documentView.width - 90) / Math.max(1, w))))
    }

    function fitPage() {
        if (!pdfDocument || !documentView)
            return
        var w = pdfDocument.pages.pageWidth(pdfDocument.currentPage)
        var h = pdfDocument.pages.pageHeight(pdfDocument.currentPage)
        setZoom(Math.max(0.12, Math.min(3.0, Math.min((documentView.width - 90) / Math.max(1, w), (documentView.height - 70) / Math.max(1, h)))))
    }

    function setZoom(value) {
        zoom = Math.max(0.12, Math.min(4.0, value))
        zoomRenderTimer.restart()
    }
    function zoomIn() { setZoom(Math.round((zoom + 0.1) * 100) / 100) }
    function zoomOut() { setZoom(Math.round((zoom - 0.1) * 100) / 100) }

    function navigateToPage(index, positionMode) {
        if (!pdfDocument || !documentView || pdfDocument.pageCount <= 0)
            return
        var document = pdfDocument
        var target = Math.max(0, Math.min(document.pageCount - 1, index))
        document.currentPage = target
        Qt.callLater(function() {
            if (document !== pdfDocument || document.currentPage !== target || target >= documentView.count)
                return
            positioningPage = true
            documentView.positionViewAtIndex(target, positionMode === undefined ? ListView.Beginning : positionMode)
            positioningPage = false
        })
        homeVisible = false
    }

    function scrollByScreen(direction) {
        if (!documentView)
            return
        var amount = Math.max(120, documentView.height * 0.88)
        var maxY = Math.max(0, documentView.contentHeight - documentView.height)
        documentView.contentY = Math.max(0, Math.min(maxY, documentView.contentY + direction * amount))
    }

    function clearOverlaySelection() {
        selectedAnnotationPage = -1
        selectedAnnotationId = ""
        selectedAnnotationData = ({})
        selectedFormPage = -1
        selectedFormId = ""
        selectedFormData = ({})
    }

    function deleteCurrentSelection() {
        if (selectedAnnotationPage >= 0 && selectedAnnotationId !== "") {
            pdfDocument.deleteTextAnnotation(selectedAnnotationPage, selectedAnnotationId)
            clearOverlaySelection()
            return
        }
        if (selectedFormPage >= 0 && selectedFormId !== "") {
            pdfDocument.deleteFormField(selectedFormPage, selectedFormId)
            clearOverlaySelection()
            return
        }
        if (selectedText !== "") {
            clearTextSelection()
            return
        }
    }

    function setPdfFullScreen(enabled) {
        if (enabled === pdfFullScreenMode)
            return
        if (enabled) {
            visibilityBeforePdfFullScreen = win.visibility
            homeVisible = false
            pdfFullScreenMode = true
            win.showFullScreen()
        } else {
            pdfFullScreenMode = false
            if (visibilityBeforePdfFullScreen === Window.Maximized)
                win.showMaximized()
            else
                win.showNormal()
        }
    }

    function keyboardTextInputActive() {
        var item = win.activeFocusItem
        return item && typeof item.cursorPosition !== "undefined"
    }

    function canUseSingleKeyShortcut() {
        return appSettings.singleKeyShortcuts && !keyboardTextInputActive()
    }

    function performanceProfileLabel() {
        if (appSettings.performanceProfile === "eco")
            return tx("performance.eco")
        if (appSettings.performanceProfile === "performance")
            return tx("performance.performance")
        return tx("performance.balanced")
    }

    function requireProvider(name) {
        if (providersState && providersState[name])
            return true
        providersDlg.open()
        return false
    }

    function clearTextSelection() {
        selectedText = ""
        selectedTextRects = []
        selectedTextPage = -1
    }

    function cancelPendingAction() {
        pendingActionPage = -1
        pendingActionTool = ""
        pendingActionRect = ({"x": 0, "y": 0, "w": 0, "h": 0})
    }

    function chooseTool(name) {
        if (tool !== name) {
            cancelPendingAction()
            if (name !== "select") {
                clearTextSelection()
                clearOverlaySelection()
            }
        }
        tool = name
        homeVisible = false
    }

    function applyPendingAction() {
        if (pendingActionPage < 0)
            return
        var r = pendingActionRect
        if (pendingActionTool === "crop")
            pdfDocument.cropPage(pendingActionPage, r.x, r.y, r.w, r.h)
        else if (pendingActionTool === "redact")
            pdfDocument.addRedaction(pendingActionPage, r.x, r.y, r.w, r.h)
        cancelPendingAction()
        chooseTool("select")
    }

    function toolHint() {
        if (pendingActionPage >= 0)
            return pendingActionTool === "crop" ? tx("tool.crop_ready") : tx("tool.redact_ready")
        if (tool === "hand") return tx("tool.hand_hint")
        if (tool === "text") return tx("tool.text_hint")
        if (tool === "highlight") return tx("tool.highlight_hint")
        if (tool === "highlightPen") return tx("tool.highlight_pen_hint")
        if (tool === "draw") return tx("tool.draw_hint")
        if (tool === "redact") return tx("tool.redact_hint")
        if (tool === "crop") return tx("tool.crop_hint")
        if (tool === "formFill") return tx("tool.form_fill_hint")
        if (tool === "formText" || tool === "formCheckbox" || tool === "formRadio" || tool === "formDropdown") return tx("tool.form_add_hint")
        return selectedText !== "" ? tx("tool.selection_ready") : tx("tool.pointer_hint")
    }

    function requestCloseTab(index) {
        documentManager.currentIndex = index
        if (pdfDocument && pdfDocument.modified) {
            pendingCloseTab = index
            closeTabDlg.open()
        } else {
            documentManager.closeTab(index)
        }
    }

    function finishCloseTabAfterSave() {
        if (pendingCloseTab >= 0) {
            var index = pendingCloseTab
            pendingCloseTab = -1
            documentManager.closeTab(index)
        }
    }

    Timer {
        id: zoomRenderTimer
        interval: appSettings.performanceProfile === "eco" ? 260 : 160
        repeat: false
        onTriggered: renderZoom = zoom
    }

    onClosing: function(close) {
        if (bookLayoutDlg.visible || (bookEditorDlg.visible && !bookEditorDlg.savePage())) {
            close.accepted = false
            return
        }
        if (pdfTools.busy) {
            close.accepted = false
            showToast("status.wait_operation", [])
            return
        }
        if (!allowWindowClose && documentManager.hasModifiedDocuments) {
            close.accepted = false
            closeAllDlg.open()
        }
    }

    Component.onCompleted: {
        if (pdfDocument && pdfDocument.recoveryAvailable)
            recoveryDlg.open()
    }

    Connections {
        target: documentManager
        function onCurrentDocumentChanged() {
            tool = "select"
            clearTextSelection()
            clearOverlaySelection()
            cancelPendingAction()
            zoom = 0.74
            renderZoom = 0.74
            if (pdfDocument && pdfDocument.recoveryAvailable)
                recoveryDlg.open()
        }
    }

    Connections {
        target: pdfDocument
        function onErrorOccurred(key, args) { showToast(key, args) }
        function onInfo(key, args) { showToast(key, args) }
        function onPasswordRequired(path) {
            passwordPath = path
            passwordInput.clear()
            passwordDlg.open()
        }
    }

    Connections {
        target: pdfTools
        function onOperationFinished(key, args) { showToast(key, args) }
        function onOperationFailed(key, args) { showToast(key, args) }
        function onProvidersChanged() { providersState = pdfTools.providers }
        function onCompareReady(results) { compareResults = results; compareResultDlg.open() }
        function onReportReady(report) { toolReport = report; reportDlg.open() }
        function onBookProgress(completed, total) { }
        function onBookTiming(completed, total, elapsedMs, remainingMs) {
            bookProgressText = tx("book.progress", [completed, total])
            bookProgressFraction = total > 0 ? completed / total : 0
            var elapsed = Math.ceil(elapsedMs / 1000)
            bookTimingText = remainingMs < 0 ? tx("book.elapsed_only", [elapsed]) :
                tx("book.elapsed_remaining", [elapsed, Math.ceil(remainingMs / 1000)])
        }
        function onBusyChanged() {
            if ((pdfTools.currentOperation === "bookOcr" || pdfTools.currentOperation === "bookBackup") && pdfTools.busy) {
                bookProgressText = ""
                bookProgressFraction = 0
                bookTimingText = ""
            }
        }
        function onBookRegionReady(folder, page, text) {
            if (folder !== bookEditorDlg.folder || page !== bookEditorDlg.index) return
            bookRegionResult.text = text
            bookRegionResultDlg.open()
        }
        function onBookReplacementPreviewReady(results) {
            bookReplaceDlg.preview = results
        }
        function onBookSearchReady(results) {
            bookSearchDlg.searchResults = results
            bookSearchDlg.open()
        }
        function onBookExportReadinessReady(results) {
            bookExportCheckDlg.exportCheckResults=results
            bookExportCheckDlg.open()
        }
        function onBookBackupProgress(completed,total) {
            bookProgressText=tx("book.backup_progress",[completed,total])
            bookProgressFraction=total>0?completed/total:0
        }
        function onBookBackupReady(results) {
            bookBackupResultDlg.backupReport=results
            bookBackupResultDlg.open()
        }
        function onBookAuditReady(results) {
            bookAuditDlg.auditResults = results
            bookAuditDlg.open()
        }
        function onBookPageOverviewReady(result) {
            bookOverviewDlg.overviewResults = result
        }
        function onBookMarginCandidatesReady(result) { bookMarginsDlg.marginResults = result }
        function onBookReviewReady(pages) {
            bookReviewDlg.pages = pages
            bookReviewDlg.open()
        }
        function onBookImagesReady(images) {
            bookOrderDlg.selected = 0
            bookOrderDlg.proceed = false
            bookOrderDlg.images = images
            bookOrderDlg.originalImages = images.slice()
            bookOrderDlg.history = []
            bookOrderDlg.open()
        }
        function onBookReady(folder, total) {
            var previousIndex = bookEditorDlg.folder === folder ? bookEditorDlg.index : 0
            bookEditorDlg.folder = folder
            bookEditorDlg.total = total
            bookEditorDlg.loadPage(Math.min(previousIndex, total - 1))
            bookEditorDlg.open()
        }
    }

    Connections {
        target: printService
        function onOperationFinished(key, args) { showToast(key, args) }
        function onOperationFailed(key, args) { showToast(key, args) }
    }

    Connections {
        target: appSettings
        function onLowMemoryModeChanged() { if (pdfDocument) pdfDocument.refreshMemoryPolicy() }
        function onAdaptivePerformanceChanged() { if (pdfDocument) pdfDocument.refreshMemoryPolicy() }
    }

    Rectangle {
        anchors.fill: parent
        z: 900
        visible: pdfTools.busy
        color: appSettings.darkMode ? "#66000000" : "#55ffffff"
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
        Rectangle {
            anchors.centerIn: parent
            width: 300
            height: (pdfTools.currentOperation === "bookOcr" || pdfTools.currentOperation === "bookBackup" || pdfTools.currentOperation === "ocr") ? 175 : pdfTools.currentOperation === "pageSelection" ? 145 : 110
            radius: 14
            color: panelColor
            border.color: borderColor
            RowLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 14
                BusyIndicator { running: pdfTools.busy }
                ColumnLayout {
                    Label { text: tx("status.processing"); font.bold: true; color: textColor }
                    Label { text: pdfTools.currentOperation; color: mutedColor; Layout.maximumWidth: 210; elide: Text.ElideRight }
                    Label { text: tx("status.ui_responsive"); color: mutedColor; font.pixelSize: 10; wrapMode: Text.WordWrap; Layout.maximumWidth: 210 }
                    Label { text: bookProgressText; visible: pdfTools.currentOperation === "bookOcr" || pdfTools.currentOperation === "bookBackup" || pdfTools.currentOperation === "ocr" }
                    ProgressBar { from: 0; to: 1; value: bookProgressFraction; Layout.fillWidth: true; visible: pdfTools.currentOperation === "bookOcr" || pdfTools.currentOperation === "bookBackup" || pdfTools.currentOperation === "ocr" }
                    Label { text: bookTimingText; visible: pdfTools.currentOperation === "bookOcr"; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    Button { text: tx("book.pause"); visible: pdfTools.currentOperation === "bookOcr"; onClicked: pdfTools.cancelBookOcr() }
                    Button { text: tx("dialog.cancel"); visible: pdfTools.currentOperation === "bookBackup" || pdfTools.currentOperation === "pageSelection" || pdfTools.currentOperation === "ocr"; onClicked: pdfTools.cancelBookOcr() }
                }
            }
        }
    }

    DropArea {
        anchors.fill: parent
        z: 1000
        onDropped: function(drop) {
            if (!drop.hasUrls)
                return
            for (var i = 0; i < drop.urls.length; ++i) {
                var url = drop.urls[i].toString()
                if (url.toLowerCase().endsWith(".pdf"))
                    documentManager.openDocument(url)
            }
            homeVisible = false
            drop.acceptProposedAction()
        }
    }

    FileDialog {
        id: openDlg
        title: tx("file.open_pdf")
        nameFilters: [tx("file.pdf_filter")]
        onAccepted: {
            documentManager.openDocument(selectedFile)
            homeVisible = false
        }
    }

    FileDialog {
        id: appendDlg
        title: tx("file.combine_pdf")
        nameFilters: [tx("file.pdf_filter")]
        onAccepted: pdfDocument.appendPdf(selectedFile)
    }

    PdfImportDialog {
        id: webPdfImportDlg
        importer: webPdfImporter
        documents: documentManager
    }

    FileDialog {
        id: saveDlg
        title: tx("file.save_pdf")
        fileMode: FileDialog.SaveFile
        nameFilters: [tx("file.pdf_filter")]
        defaultSuffix: "pdf"
        onAccepted: {
            if (pdfDocument.saveAs(selectedFile)) {
                if (pendingAfterSave === "closeTab")
                    finishCloseTabAfterSave()
                pendingAfterSave = ""
            }
        }
    }

    FileDialog {
        id: extractDlg
        title: tx("file.extract_page")
        fileMode: FileDialog.SaveFile
        nameFilters: [tx("file.pdf_filter")]
        defaultSuffix: "pdf"
        onAccepted: pdfDocument.extractPage(pdfDocument.currentPage, selectedFile)
    }

    FileDialog {
        id: imageDlg
        title: tx("file.insert_image")
        nameFilters: [tx("file.image_filter")]
        onAccepted: pdfDocument.addImage(pdfDocument.currentPage, selectedFile)
    }

    FileDialog {
        id: signatureDlg
        title: tx("file.insert_signature")
        nameFilters: [tx("file.image_filter")]
        onAccepted: pdfDocument.addImage(pdfDocument.currentPage, selectedFile, 0.56, 0.72, 0.28, 0.16)
    }

    FileDialog {
        id: protectDlg
        title: tx("file.create_protected")
        fileMode: FileDialog.SaveFile
        nameFilters: [tx("file.pdf_filter")]
        defaultSuffix: "pdf"
        onAccepted: pdfDocument.protectCopy(selectedFile, userPass.text, ownerPass.text,
                                             allowPrint.checked, allowCopy.checked, allowModify.checked)
    }

    FileDialog {
        id: compareDlg
        title: tx("file.compare_with")
        nameFilters: [tx("file.pdf_filter")]
        onAccepted: pdfTools.startComparePdf(pdfDocument.filePath, selectedFile, 0)
    }

    FileDialog {
        id: toolOutputDlg
        property string operation: ""
        title: tx("file.choose_output")
        fileMode: FileDialog.SaveFile
        nameFilters: [tx("file.pdf_filter")]
        defaultSuffix: "pdf"
        onAccepted: {
            if (pdfDocument.modified) {
                showToast("tools.saved_source_required",[])
                return
            }
            if (operation === "optimize")
                pdfTools.startOptimizePdf(pdfDocument.filePath, selectedFile)
            else if (operation === "linearize")
                pdfTools.startLinearizePdf(pdfDocument.filePath, selectedFile)
            else if (operation === "repair")
                pdfTools.startRepairPdf(pdfDocument.filePath, selectedFile)
            else if (operation === "safeFlatten")
                pdfTools.startSafeFlattenPdf(pdfDocument.filePath, selectedFile, 150)
            else if (operation === "ocr")
                pdfTools.startOcrToSearchablePdf(pdfDocument.filePath, selectedFile, ocrDlg.languages, ocrDpi.value, "", ocrPreserveText.checked)
            else if (operation === "decrypt")
                pdfTools.startDecryptPdf(pdfDocument.filePath, selectedFile, decryptPassword.text)
        }
    }

    FolderDialog {
        id: imagesFolderDlg
        title: tx("file.choose_folder")
        onAccepted: pdfTools.startExportImages(pdfDocument.filePath, selectedFolder, exportDpi.value)
    }

    FolderDialog {
        id: splitFolderDlg
        title: tx("file.choose_folder")
        onAccepted: {
            if (pdfDocument.modified) showToast("tools.saved_source_required",[])
            else pdfTools.startSplitPdf(pdfDocument.filePath, selectedFolder, splitPages.value)
        }
    }

    FileDialog {
        id: batchOptimizeFilesDlg
        title: tx("file.batch_optimize")
        fileMode: FileDialog.OpenFiles
        nameFilters: [tx("file.pdf_filter")]
        onAccepted: {
            batchOptimizeFolderDlg.inputs = selectedFiles
            batchOptimizeFolderDlg.open()
        }
    }

    FolderDialog {
        id: batchOptimizeFolderDlg
        property var inputs: []
        title: tx("file.choose_folder")
        onAccepted: {
            var paths = []
            for (var i = 0; i < inputs.length; ++i)
                paths.push(inputs[i].toString())
            pdfTools.startBatchOptimize(paths, selectedFolder)
            inputs = []
        }
        onRejected: inputs = []
    }

    FileDialog {
        id: imageToPdfInputDlg
        title: tx("file.image_to_pdf")
        fileMode: FileDialog.OpenFiles
        nameFilters: [tx("file.image_filter")]
        onAccepted: {
            var paths = []
            for (var i = 0; i < selectedFiles.length; ++i)
                paths.push(selectedFiles[i].toString())
            pendingImagePaths = paths
            imageToPdfOutputDlg.open()
        }
    }

    FileDialog {
        id: imageToPdfOutputDlg
        title: tx("file.choose_output")
        fileMode: FileDialog.SaveFile
        nameFilters: [tx("file.pdf_filter")]
        defaultSuffix: "pdf"
        onAccepted: {
            pdfTools.startImagesToPdf(pendingImagePaths, selectedFile)
            pendingImagePaths = []
        }
        onRejected: pendingImagePaths = []
    }

    FileDialog {
        id: officeInputDlg
        title: tx("file.office_to_pdf")
        nameFilters: [tx("file.office_filter")]
        onAccepted: officeFolderDlg.pendingOffice = selectedFile
    }

    FolderDialog {
        id: officeFolderDlg
        property string pendingOffice: ""
        title: tx("file.choose_folder")
        onPendingOfficeChanged: {
            if (pendingOffice !== "")
                open()
        }
        onAccepted: {
            pdfTools.startOfficeToPdf(pendingOffice, selectedFolder)
            pendingOffice = ""
        }
        onRejected: pendingOffice = ""
    }

    Dialog {
        id: passwordDlg
        title: tx("dialog.password_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("dialog.password_required"); wrapMode: Text.WordWrap; Layout.preferredWidth: 420 }
            TextField { id: passwordInput; placeholderText: tx("dialog.password"); echoMode: TextInput.Password; Layout.fillWidth: true; onAccepted: passwordOk.clicked() }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: passwordDlg.reject() }
            Button {
                id: passwordOk
                text: tx("dialog.open")
                highlighted: true
                onClicked: {
                    if (documentManager.openDocumentWithPassword(passwordPath, passwordInput.text))
                        passwordDlg.accept()
                }
            }
        }
    }

    Dialog {
        id: closeTabDlg
        title: tx("dialog.unsaved_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("dialog.unsaved_tab"); wrapMode: Text.WordWrap; Layout.preferredWidth: 440 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: { pendingCloseTab = -1; closeTabDlg.reject() } }
            Button {
                text: tx("dialog.discard")
                onClicked: {
                    var index = pendingCloseTab
                    pdfDocument.newDocument()
                    pendingCloseTab = -1
                    documentManager.closeTab(index)
                    closeTabDlg.accept()
                }
            }
            Button {
                text: tx("dialog.save")
                highlighted: true
                onClicked: {
                    if (pdfDocument.filePath === "") {
                        pendingAfterSave = "closeTab"
                        saveDlg.open()
                    } else if (pdfDocument.save()) {
                        finishCloseTabAfterSave()
                    }
                    closeTabDlg.accept()
                }
            }
        }
    }

    Dialog {
        id: closeAllDlg
        title: tx("dialog.unsaved_title")
        modal: true
        closePolicy: Popup.NoAutoClose
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("dialog.unsaved_all"); wrapMode: Text.WordWrap; Layout.preferredWidth: 470 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: closeAllDlg.reject() }
            Button {
                text: tx("dialog.discard_all")
                onClicked: {
                    allowWindowClose = true
                    closeAllDlg.accept()
                    Qt.quit()
                }
            }
        }
    }

    Dialog {
        id: textDlg
        title: tx("dialog.insert_text")
        modal: true
        standardButtons: Dialog.NoButton
        property real nx: 0.15
        property real ny: 0.2
        ColumnLayout {
            anchors.fill: parent
            TextArea { id: textInput; placeholderText: tx("dialog.enter_text"); Layout.preferredWidth: 420; Layout.preferredHeight: 90; wrapMode: TextEdit.Wrap; selectByMouse: true }
            RowLayout {
                Label { text: tx("dialog.size") }
                SpinBox { id: fontSize; from: 8; to: 96; value: 18 }
            }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: textDlg.reject() }
            Button { text: tx("dialog.ok"); highlighted: true; onClicked: textDlg.accept() }
        }
        onAccepted: {
            var createdId = pdfDocument.addText(pdfDocument.currentPage, nx, ny, textInput.text, fontSize.value)
            if (createdId !== "") {
                selectedAnnotationPage = pdfDocument.currentPage
                selectedAnnotationId = createdId
                clearTextSelection()
                // Return to Pointer mode so the new text is visibly selected and
                // can be removed immediately with Delete/Backspace or the toolbar button.
                tool = "select"
            }
            textInput.clear()
        }
    }

    Dialog {
        id: editTextDlg
        title: tx("dialog.edit_inserted_text")
        modal: true
        standardButtons: Dialog.NoButton
        property int page: -1
        property string annotationId: ""
        property real nx: 0
        property real ny: 0
        property int strikeStart: -1
        property int strikeLength: 0
        onOpened: {
            var d = pdfDocument.textAnnotation(page, annotationId)
            if (!d || !d.id) { reject(); return }
            nx = d.x
            ny = d.y
            strikeStart = d.strikeStart
            strikeLength = d.strikeLength
            editTextInput.text = d.text
            editTextSize.value = d.fontSize
            editTextInput.forceActiveFocus()
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 9
            Label { text: tx("dialog.edit_text_help"); color: mutedColor; wrapMode: Text.WordWrap; Layout.preferredWidth: 460 }
            TextArea {
                id: editTextInput
                Layout.preferredWidth: 460
                Layout.preferredHeight: 110
                wrapMode: TextEdit.Wrap
                selectByMouse: true
            }
            RowLayout {
                Label { text: tx("dialog.size") }
                SpinBox { id: editTextSize; from: 8; to: 144; value: 18 }
                Item { Layout.fillWidth: true }
                Button {
                    text: tx("action.strike_selected_text")
                    onClicked: {
                        var a = Math.min(editTextInput.selectionStart, editTextInput.selectionEnd)
                        var b = Math.max(editTextInput.selectionStart, editTextInput.selectionEnd)
                        editTextDlg.strikeStart = b > a ? a : -1
                        editTextDlg.strikeLength = b > a ? b - a : 0
                    }
                }
                Button { text: tx("action.clear_strike"); onClicked: { editTextDlg.strikeStart = -1; editTextDlg.strikeLength = 0 } }
            }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: editTextDlg.reject() }
            Button { text: tx("dialog.apply"); highlighted: true; enabled: editTextInput.text.length > 0; onClicked: editTextDlg.accept() }
        }
        onAccepted: {
            pdfDocument.updateTextAnnotation(page, annotationId, editTextInput.text, nx, ny,
                                             editTextSize.value, strikeStart, strikeLength)
            selectedAnnotationData = pdfDocument.textAnnotation(page, annotationId)
        }
    }

    Dialog {
        id: formValueDlg
        title: tx("dialog.form_value")
        modal: true
        standardButtons: Dialog.NoButton
        property int page: -1
        property string formId: ""
        property var data: ({})
        onOpened: {
            data = pdfDocument.formAnnotation(page, formId)
            formTextValue.text = data.value || ""
            if (data.options && data.options.length > 0) {
                formDropdown.model = data.options
                formDropdown.currentIndex = Math.max(0, data.selectedIndex || 0)
            }
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("dialog.form_local_note"); color: mutedColor; wrapMode: Text.WordWrap; Layout.preferredWidth: 420 }
            TextField { id: formTextValue; visible: formValueDlg.data.type === "text"; Layout.preferredWidth: 420; placeholderText: tx("action.form_text_field") }
            ComboBox { id: formDropdown; visible: formValueDlg.data.type === "dropdown"; Layout.preferredWidth: 420 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: formValueDlg.reject() }
            Button { text: tx("dialog.apply"); highlighted: true; onClicked: formValueDlg.accept() }
        }
        onAccepted: {
            var v = data.type === "dropdown" ? formDropdown.currentText : formTextValue.text
            pdfDocument.updateFormField(page, formId, v, data.checked || false,
                                        data.type === "dropdown" ? formDropdown.currentIndex : (data.selectedIndex || 0))
            selectedFormData = pdfDocument.formAnnotation(page, formId)
        }
    }

    Dialog {
        id: waterDlg
        title: tx("dialog.watermark")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            TextField { id: waterText; placeholderText: tx("dialog.watermark_placeholder"); Layout.preferredWidth: 380 }
            RowLayout {
                Label { text: tx("dialog.opacity") }
                Slider { id: waterOpacity; from: 10; to: 90; value: 35; Layout.fillWidth: true }
            }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: waterDlg.reject() }
            Button { text: tx("dialog.ok"); highlighted: true; onClicked: waterDlg.accept() }
        }
        onAccepted: pdfDocument.addWatermark(waterText.text, 42, waterOpacity.value)
    }

    Dialog {
        id: batesDlg
        title: tx("dialog.bates_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            TextField { id: batesPrefix; placeholderText: tx("dialog.bates_prefix"); Layout.preferredWidth: 360 }
            RowLayout {
                Label { text: tx("dialog.bates_start") }
                SpinBox { id: batesStart; from: 0; to: 9999999; value: 1 }
            }
            RowLayout {
                Label { text: tx("dialog.bates_padding") }
                SpinBox { id: batesPadding; from: 1; to: 12; value: 6 }
            }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: batesDlg.reject() }
            Button { text: tx("dialog.apply"); highlighted: true; onClicked: batesDlg.accept() }
        }
        onAccepted: pdfDocument.addBatesNumbers(batesPrefix.text, batesStart.value, batesPadding.value)
    }

    Dialog {
        id: securityDlg
        title: tx("dialog.protect")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("dialog.encrypted_interoperable"); font.bold: true }
            TextField { id: userPass; placeholderText: tx("dialog.open_password"); echoMode: TextInput.Password; Layout.preferredWidth: 420 }
            TextField { id: ownerPass; placeholderText: tx("dialog.owner_password"); echoMode: TextInput.Password }
            CheckBox { id: allowPrint; text: tx("dialog.allow_printing"); checked: true }
            CheckBox { id: allowCopy; text: tx("dialog.allow_copying") }
            CheckBox { id: allowModify; text: tx("dialog.allow_modifications") }
            Label { text: tx("dialog.security_provider"); color: mutedColor }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: securityDlg.reject() }
            Button { text: tx("dialog.save"); highlighted: true; enabled: providersState.qpdf; onClicked: securityDlg.accept() }
        }
        onAccepted: protectDlg.open()
    }

    Dialog {
        id: decryptDlg
        title: tx("dialog.decrypt_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            TextField { id: decryptPassword; placeholderText: tx("dialog.password"); echoMode: TextInput.Password; Layout.preferredWidth: 380 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: decryptDlg.reject() }
            Button {
                text: tx("dialog.continue")
                highlighted: true
                onClicked: {
                    toolOutputDlg.operation = "decrypt"
                    decryptDlg.accept()
                    toolOutputDlg.open()
                }
            }
        }
    }

    Dialog {
        id: ocrDlg
        readonly property string languages: ocrLanguageMode.currentIndex === 3
                                            ? ocrLanguages.text.trim() : ocrLanguageMode.currentValue
        title: tx("dialog.ocr_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("dialog.ocr_local_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 460 }
            ComboBox {
                id: ocrLanguageMode
                Layout.fillWidth: true
                Accessible.name: tx("dialog.ocr_language")
                textRole: "label"
                valueRole: "code"
                model: [
                    { label: tx("dialog.ocr_bilingual"), code: pdfTools.defaultOcrLanguages },
                    { label: tx("language.english"), code: "eng" },
                    { label: tx("language.arabic"), code: "ara" },
                    { label: tx("dialog.ocr_custom"), code: "" }
                ]
            }
            TextField {
                id: ocrLanguages
                visible: ocrLanguageMode.currentIndex === 3
                text: pdfTools.defaultOcrLanguages
                Accessible.name: tx("dialog.ocr_language")
                Layout.fillWidth: true
            }
            RowLayout {
                Label { text: tx("dialog.dpi") }
                SpinBox { id: ocrDpi; from: 100; to: 300; value: 150 }
            }
            CheckBox { id:ocrPreserveText; text:tx("dialog.ocr_preserve_text"); checked:false; Layout.fillWidth:true }
            Label { text:tx("dialog.ocr_preserve_note"); visible:ocrPreserveText.checked; wrapMode:Text.WordWrap; Layout.preferredWidth:460 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: ocrDlg.reject() }
            Button {
                text: tx("dialog.create")
                highlighted: true
                enabled: providersState.qpdf && (providersState.tesseract || ocrPreserveText.checked) && ocrDlg.languages.length > 0
                onClicked: {
                    toolOutputDlg.operation = "ocr"
                    ocrDlg.accept()
                    toolOutputDlg.open()
                }
            }
        }
    }

    Dialog {
        id: exportImagesDlg
        title: tx("dialog.export_images_title")
        modal: true
        standardButtons: Dialog.NoButton
        RowLayout {
            anchors.fill: parent
            Label { text: tx("dialog.dpi") }
            SpinBox { id: exportDpi; from: 72; to: 300; value: 144 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: exportImagesDlg.reject() }
            Button { text: tx("dialog.choose_folder"); highlighted: true; onClicked: { exportImagesDlg.accept(); imagesFolderDlg.open() } }
        }
    }

    Dialog {
        id: pageSelectionDlg
        title:tx("tools.page_plan")
        modal:true
        anchors.centerIn:parent
        width:Math.min(win.width-40,560)
        property string sourcePath:""
        property int sourceCount:0
        property var plan:pdfTools.previewPdfPagePlan(pageSelectionSpec.text,sourceCount)
        function begin() {
            if (pdfDocument.modified || pdfTools.busy || !pdfDocument.filePath) return
            sourcePath=pdfDocument.filePath
            sourceCount=pdfDocument.pageCount
            pageSelectionSpec.text=sourceCount<=2000 ? (sourceCount===1?"1":"1-"+sourceCount) : ""
            open()
        }
        ColumnLayout {
            width:parent.width
            Label { text:tx("tools.page_plan_note"); wrapMode:Text.WordWrap; Layout.fillWidth:true }
            TextField {
                id:pageSelectionSpec
                Layout.fillWidth:true
                maximumLength:16000
                placeholderText:"3, 1-2, 7-5"
            }
            Label { text:tx("tools.page_plan_count",[pageSelectionDlg.plan.length,pageSelectionDlg.sourceCount]); Layout.fillWidth:true }
            Label {
                text:pageSelectionDlg.plan.length ? pageSelectionDlg.plan.slice(0,40).join(", ")+(pageSelectionDlg.plan.length>40?" …":"") : tx("tools.error.page_plan")
                wrapMode:Text.WordWrap
                textFormat:Text.PlainText
                Layout.fillWidth:true
            }
            Label { text:tx("tools.page_plan_external_note"); visible:Qt.platform.os==="android"; wrapMode:Text.WordWrap; Layout.fillWidth:true }
        }
        footer:DialogButtonBox {
            Button {text:tx("dialog.cancel");onClicked:pageSelectionDlg.close()}
            Button {
                text:tx("dialog.save")
                highlighted:true
                enabled:pageSelectionDlg.plan.length>0 && !pdfTools.busy
                onClicked: {
                    pageSelectionOutput.sourcePath=pageSelectionDlg.sourcePath
                    pageSelectionOutput.spec=pageSelectionSpec.text
                    pageSelectionDlg.close()
                    pageSelectionOutput.open()
                }
            }
        }
    }
    FileDialog {
        id:pageSelectionOutput
        property string sourcePath:""
        property string spec:""
        title:tx("file.choose_output")
        fileMode:FileDialog.SaveFile
        defaultSuffix:"pdf"
        nameFilters:[tx("file.pdf_filter")]
        onAccepted: {
            if (pdfDocument.modified || pdfDocument.filePath!==sourcePath) {
                showToast("tools.error.page_plan_changed",[])
                return
            }
            pdfTools.startSelectPdfPages(sourcePath,selectedFile.toString(),spec)
        }
    }
    Dialog {
        id: splitDlg
        title: tx("dialog.split_title")
        modal: true
        standardButtons: Dialog.NoButton
        RowLayout {
            anchors.fill: parent
            Label { text: tx("dialog.pages_per_file") }
            SpinBox { id: splitPages; from: 1; to: 100; value: 1 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: splitDlg.reject() }
            Button { text: tx("dialog.choose_folder"); highlighted: true; onClicked: { splitDlg.accept(); splitFolderDlg.open() } }
        }
    }

    Dialog {
        id: recoveryDlg
        title: tx("dialog.recovery_title")
        modal: true
        closePolicy: Popup.NoAutoClose
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            Label { text: tx("dialog.recovery_found"); wrapMode: Text.WordWrap; Layout.preferredWidth: 430 }
            Label { text: tx("dialog.recovery_choice"); color: mutedColor; wrapMode: Text.WordWrap }
            RowLayout {
                Button { text: tx("dialog.recover"); highlighted: true; onClicked: { pdfDocument.recoverAutosave(); recoveryDlg.close(); homeVisible = false } }
                Button { text: tx("dialog.discard"); onClicked: { pdfDocument.discardRecovery(); recoveryDlg.close() } }
            }
        }
    }

    Dialog {
        id: searchDlg
        title: tx("dialog.find_title")
        modal: true
        standardButtons: Dialog.NoButton
        property var hits: []
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                TextField { id: searchInput; placeholderText: tx("dialog.search_text"); Layout.preferredWidth: 420; onAccepted: findBtn.clicked() }
                Button { id: findBtn; text: tx("dialog.find"); onClicked: searchDlg.hits = pdfDocument.searchText(searchInput.text, 200) }
            }
            Label { text: tx("dialog.results", [i18n.number(searchDlg.hits.length)]); color: mutedColor }
            ListView {
                Layout.preferredWidth: 560
                Layout.preferredHeight: 360
                clip: true
                model: searchDlg.hits
                delegate: ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    text: tx("dialog.page_result", [i18n.number(modelData.page + 1), modelData.excerpt])
                    onClicked: { pdfDocument.currentPage = modelData.page; searchDlg.close(); homeVisible = false }
                }
            }
            Label { text: tx("dialog.search_note"); color: mutedColor; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: searchDlg.close() } }
    }

    Dialog {
        id: compareResultDlg
        title: tx("dialog.compare_results")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("dialog.compare_count", [i18n.number(compareResults.length)]); color: mutedColor }
            ListView {
                Layout.preferredWidth: 520
                Layout.preferredHeight: 380
                model: compareResults
                clip: true
                delegate: ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    text: tx("dialog.compare_row", [i18n.number(modelData.page + 1), i18n.decimal(modelData.differencePercent, 2)])
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: compareResultDlg.close() } }
    }

    Dialog {
        id: bookOptionsDlg
        title: tx("book.options")
        onOpened: bookLanguage.currentIndex=0
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        ColumnLayout {
            ComboBox {
                id: bookLanguage
                Layout.fillWidth: true
                model: (providersState && providersState.tesseract ? [
                    {label: tx("book.lang_both"), code: "eng+ara"},
                    {label: tx("book.lang_ar"), code: "ara"},
                    {label: tx("book.lang_en"), code: "eng"},
                    {label: tx("book.lang_auto"), code: "auto"}
                ] : []).concat([{label:tx("book.lang_embedded"),code:"embedded"}])
                textRole: "label"
                valueRole: "code"
            }
            Label { text: tx("book.lang_auto_note"); visible: bookLanguage.currentValue === "auto"; wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Label { text: tx("book.lang_embedded_note"); visible: bookLanguage.currentValue==="embedded"; wrapMode:Text.WordWrap; Layout.preferredWidth:380 }
            Label { text: tx("book.dpi") }
            SpinBox { id: bookDpi; from: 100; to: 300; stepSize: 50; value: 300; editable: true }
            CheckBox { id: bookClean; text: tx("book.clean"); checked: true }
            Label { text: tx("book.clean_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            CheckBox { id: bookOrientationAuto; text: tx("book.orientation_auto"); checked: false; enabled:bookLanguage.currentValue!=="embedded" }
            Label { text: tx("book.orientation_note"); visible: bookOrientationAuto.checked; wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            CheckBox { id: bookAutoCrop; text: tx("book.auto_crop"); checked: false }
            Button { text: tx("book.scan_profile"); onClicked: bookScanProfileDlg.open() }
            Label { text: tx("book.auto_crop_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            ComboBox {
                id: bookSpreadOrder
                Layout.fillWidth: true
                visible: bookInputMode !== "pdf"
                model: [tx("book.spread_none"), tx("book.spread_ltr"), tx("book.spread_rtl"),
                        tx("book.spread_auto_ltr"), tx("book.spread_auto_rtl")]
            }
            Label { text: tx("book.spread_note"); visible: bookInputMode !== "pdf"; wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
        }
        onAccepted: {
            if (Qt.platform.os==="android") {
                var local=pdfTools.createLocalBookFolder()
                if (!local) {pdfTools.discardBookZipReview();bookInputImages=[];return}
                if (bookInputMode==="pdf")
                    pdfTools.startBookOcr(pdfDocument.filePath,local,bookLanguage.currentValue,bookDpi.value,bookClean.checked,bookAutoCrop.checked,bookOrientationAuto.checked,bookScanProfileDlg.profile)
                else {
                    var started=bookInputMode==="archive"
                        ? pdfTools.startBookFromReviewedZip(bookInputImages,local,bookClean.checked,bookSpreadOrder.currentIndex,bookLanguage.currentValue,bookDpi.value,bookAutoCrop.checked,bookOrientationAuto.checked,bookScanProfileDlg.profile)
                        : pdfTools.startBookFromImages(bookInputImages,local,bookClean.checked,bookSpreadOrder.currentIndex,bookLanguage.currentValue,bookDpi.value,bookAutoCrop.checked,bookOrientationAuto.checked,bookScanProfileDlg.profile)
                    if (!started) pdfTools.discardBookZipReview()
                }
                bookInputImages=[]
                bookInputArchive=""
            } else if (bookInputMode === "pdf")
                bookCreateDlg.open()
            else
                bookImageDestinationDlg.open()
        }
        onRejected: {
            pdfTools.discardBookZipReview()
            bookInputImages = []
        }
    }
    Dialog {
        id: bookOrderDlg
        property var images: []
        property var originalImages: []
        property var history: []
        property var currentPhoto: images[selected] || ({})
        property int selected: 0
        property bool proceed: false
        onClosed: {
            if (!proceed) pdfTools.discardBookZipReview()
            images = []
            originalImages = []
            history = []
        }
        title: tx("book.order")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 60, 850)
        height: Math.min(win.height - 60, 630)
        standardButtons: Dialog.NoButton
        function remember() {
            var stack=history.slice()
            stack.push({rows:images.slice(),index:selected})
            if (stack.length>10) stack.shift()
            history=stack
        }
        function undo() {
            if (!history.length) return
            var stack=history.slice()
            var snapshot=stack.pop()
            images=snapshot.rows
            selected=snapshot.index
            history=stack
            photoList.positionViewAtIndex(selected,ListView.Contain)
        }
        function resetOrder() {
            remember()
            images=originalImages.slice()
            selected=0
            photoList.positionViewAtIndex(0,ListView.Contain)
        }
        function reverseOrder() {
            remember()
            images=images.slice().reverse()
            selected=images.length-1-selected
            photoList.positionViewAtIndex(selected,ListView.Contain)
        }
        function move(delta) {
            var next = selected + delta
            if (next < 0 || next >= images.length || next===selected) return
            remember()
            var rows = images.slice()
            var item = rows.splice(selected, 1)[0]
            rows.splice(next, 0, item)
            images = rows
            selected = next
            photoList.positionViewAtIndex(next, ListView.Contain)
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.order_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            RowLayout {
                Layout.fillHeight: true
                Layout.fillWidth: true
                ListView {
                    id: photoList
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    clip: true
                    model: bookOrderDlg.images
                    currentIndex: bookOrderDlg.selected
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        width: photoList.width
                        contentItem: Label {
                            text: parent.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        text: (index + 1) + ". " + modelData.name +
                              (modelData.duplicate ? " — " + tx("book.duplicate") :
                               modelData.similar ? " — " + tx("book.similar_photo") : "") +
                              (modelData.filenameGap > 0 ? " — " + tx("book.filename_gap", [modelData.filenameGap]) : "") +
                              (modelData.numberCollision ? " — " + tx("book.number_collision") : "")
                        highlighted: index === bookOrderDlg.selected
                        onClicked: bookOrderDlg.selected = index
                    }
                }
                Image {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    source: bookOrderDlg.currentPhoto.preview || ""
                    sourceSize.width: 700
                    sourceSize.height: 700
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: bookOrderDlg.currentPhoto.width!==undefined
                text: visible ? tx("book.photo_details",[bookOrderDlg.currentPhoto.width,bookOrderDlg.currentPhoto.height,
                    (bookOrderDlg.currentPhoto.bytes/1048576).toFixed(2)]) : ""
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: bookOrderDlg.currentPhoto.filenameGap>0
                text: visible ? tx("book.gap_range",[bookOrderDlg.currentPhoto.gapFirst,bookOrderDlg.currentPhoto.gapLast]) : ""
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: {
                    var p=bookOrderDlg.currentPhoto
                    var hints=[]
                    if (p.lowContrast) hints.push(tx("book.photo_faint"))
                    if (p.mostlyDark) hints.push(tx("book.photo_dark"))
                    if (p.mostlyWhite) hints.push(tx("book.photo_white"))
                    if (p.darkEdges) hints.push(tx("book.photo_edges"))
                    if (p.unevenIllumination) hints.push(tx("book.photo_uneven"))
                    return hints.join(" · ")
                }
                visible: text.length>0
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Button { text: tx("book.move_first"); enabled: bookOrderDlg.selected>0; onClicked: bookOrderDlg.move(-bookOrderDlg.selected) }
                Button { text: tx("book.move_last"); enabled: bookOrderDlg.selected+1<bookOrderDlg.images.length; onClicked: bookOrderDlg.move(bookOrderDlg.images.length-1-bookOrderDlg.selected) }
                Button { text: tx("book.reverse_order"); enabled: bookOrderDlg.images.length>1; onClicked: bookOrderDlg.reverseOrder() }
                Button { text: tx("book.undo_order"); enabled: bookOrderDlg.history.length>0; onClicked: bookOrderDlg.undo() }
                Button { text: tx("book.reset_order"); enabled: bookOrderDlg.history.length>0; onClicked: bookOrderDlg.resetOrder() }
            }
            RowLayout {
                Button { text: tx("book.move_up"); enabled: bookOrderDlg.selected > 0; onClicked: bookOrderDlg.move(-1) }
                Button { text: tx("book.move_down"); enabled: bookOrderDlg.selected + 1 < bookOrderDlg.images.length; onClicked: bookOrderDlg.move(1) }
                Button {
                    text: tx("book.remove_image")
                    enabled: bookOrderDlg.images.length > 1
                    onClicked: {
                        bookOrderDlg.remember()
                        var rows = bookOrderDlg.images.slice()
                        rows.splice(bookOrderDlg.selected, 1)
                        bookOrderDlg.selected = Math.min(bookOrderDlg.selected, rows.length - 1)
                        bookOrderDlg.images = rows
                    }
                }
                Item { Layout.fillWidth: true }
                Label { text: tx("book.selection_count",[bookOrderDlg.images.length,bookOrderDlg.originalImages.length]) }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.continue")
                enabled: bookOrderDlg.images.length > 0 && !pdfTools.busy
                onClicked: {
                    var ordered = []
                    for (var i = 0; i < bookOrderDlg.images.length; ++i)
                        ordered.push(bookOrderDlg.images[i].path)
                    bookInputImages = ordered
                    bookOrderDlg.proceed = true
                    bookOrderDlg.close()
                    if (bookInputMode === "append-images" || bookInputMode === "append-archive")
                        bookAppendImagesOptions.open()
                    else
                        bookOptionsDlg.open()
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookOrderDlg.close() }
        }
    }
    FileDialog {
        id: bookImagesDlg
        title: tx("book.from_images")
        fileMode: FileDialog.OpenFiles
        nameFilters: [tx("file.image_filter")]
        onAccepted: {
            var paths = []
            for (var i = 0; i < selectedFiles.length; ++i)
                paths.push(selectedFiles[i].toString())
            bookInputMode = "images"
            pdfTools.startInspectBookImages(paths)
        }
    }
    FileDialog {
        id: bookArchiveDlg
        title: tx("book.from_archive")
        nameFilters: [tx("book.archive_filter")]
        onAccepted: {
            bookInputArchive = selectedFile.toString()
            bookInputMode = "archive"
            pdfTools.startInspectBookZip(bookInputArchive)
        }
    }
    FolderDialog {
        id: bookImageSourceDlg
        title: tx("book.from_folder")
        onAccepted: {
            bookInputMode = "images"
            pdfTools.startInspectBookFolder(selectedFolder.toString())
        }
    }
    FolderDialog {
        id: bookImageDestinationDlg
        title: tx("book.create_folder")
        onAccepted: {
            bookProgressText = ""
            var started=bookInputMode === "archive"
                ? pdfTools.startBookFromReviewedZip(bookInputImages, selectedFolder.toString(), bookClean.checked, bookSpreadOrder.currentIndex, bookLanguage.currentValue, bookDpi.value, bookAutoCrop.checked, bookOrientationAuto.checked, bookScanProfileDlg.profile)
                : pdfTools.startBookFromImages(bookInputImages, selectedFolder.toString(), bookClean.checked, bookSpreadOrder.currentIndex, bookLanguage.currentValue, bookDpi.value, bookAutoCrop.checked, bookOrientationAuto.checked, bookScanProfileDlg.profile)
            if (!started) pdfTools.discardBookZipReview()
            bookInputImages = []
            bookInputArchive = ""
        }
        onRejected: {
            pdfTools.discardBookZipReview()
            bookInputImages = []
            bookInputArchive = ""
        }
    }
    FolderDialog {
        id: bookCreateDlg
        title: tx("book.create_folder")
        onAccepted: {
            bookProgressText = ""
            pdfTools.startBookOcr(pdfDocument.filePath, selectedFolder.toString(), bookLanguage.currentValue, bookDpi.value, bookClean.checked, bookAutoCrop.checked, bookOrientationAuto.checked, bookScanProfileDlg.profile)
        }
    }
    FolderDialog {
        id: bookBackupDestinationDlg
        title: tx("book.backup_destination")
        onAccepted: pdfTools.startBookBackup(bookEditorDlg.folder,selectedFolder.toString())
    }
    FolderDialog {
        id: bookBackupVerifyDlg
        title: tx("book.backup_verify")
        onAccepted: pdfTools.startVerifyBookBackup(selectedFolder.toString())
    }
    Dialog {
        id: bookBackupResultDlg
        property var backupReport: ({})
        title: tx("book.backup_verified")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width-40,620)
        standardButtons: Dialog.NoButton
        ColumnLayout {
            width: parent.width
            Label { text: tx("book.backup_verified_note"); wrapMode:Text.WordWrap; Layout.fillWidth:true }
            TextArea {
                text: bookBackupResultDlg.backupReport.folder || ""
                readOnly:true
                textFormat:TextEdit.PlainText
                wrapMode:TextEdit.Wrap
                Layout.fillWidth:true
            }
            Label {
                text: tx("book.backup_counts",[bookBackupResultDlg.backupReport.files || 0,
                    ((bookBackupResultDlg.backupReport.bytes || 0)/1048576).toFixed(2),
                    bookBackupResultDlg.backupReport.recognized || 0,bookBackupResultDlg.backupReport.pages || 0])
                wrapMode:Text.WordWrap
                Layout.fillWidth:true
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.open")
                enabled: !pdfTools.busy && !!bookBackupResultDlg.backupReport.folder
                onClicked: {
                    if (!bookEditorDlg.savePage()) return
                    var path=bookBackupResultDlg.backupReport.folder
                    var info=pdfTools.bookInfo(path)
                    if (!info.pageCount) {showToast("book.error.folder",[]);return}
                    bookEditorDlg.folder=path
                    bookEditorDlg.total=info.pageCount
                    bookEditorDlg.loadPage(0)
                    bookBackupResultDlg.close()
                    bookEditorDlg.open()
                }
            }
            Button { text:tx("dialog.close"); onClicked:bookBackupResultDlg.close() }
        }
    }
    Dialog {
        id: localBookProjectsDlg
        title:tx("book.open")
        modal:true
        anchors.centerIn:parent
        width:Math.min(win.width-40,600)
        height:Math.min(win.height-40,500)
        property var projects:[]
        onOpened:projects=pdfTools.localBookProjects()
        ColumnLayout {
            anchors.fill:parent
            Label { text:tx("book.local_projects_note"); wrapMode:Text.WordWrap; Layout.fillWidth:true }
            ListView {
                Layout.fillWidth:true
                Layout.fillHeight:true
                clip:true
                model:localBookProjectsDlg.projects
                delegate:ItemDelegate {
                    required property var modelData
                    width:ListView.view.width
                    text:modelData.title+" · "+modelData.pages
                    onClicked: {
                        var folder=modelData.folder
                        localBookProjectsDlg.close()
                        if (modelData.pending) {
                            bookRecoverDlg.folder=folder
                            bookRecoverDlg.open()
                        } else {
                            bookEditorDlg.folder=folder
                            bookEditorDlg.total=modelData.pages
                            bookEditorDlg.loadPage(0)
                            bookEditorDlg.open()
                        }
                    }
                }
            }
        }
        footer:DialogButtonBox {
            Button {text:tx("dialog.close");onClicked:localBookProjectsDlg.close()}
        }
    }
    FolderDialog {
        id: bookOpenDlg
        title: tx("book.open")
        onAccepted: {
            var info = pdfTools.bookInfo(selectedFolder.toString())
            if (info.pendingImport) {
                bookRecoverDlg.folder = pdfTools.normalizePath(selectedFolder.toString())
                bookRecoverDlg.open()
                return
            }
            if (!info.pageCount) {
                showToast("book.error.folder", [])
                return
            }
            bookEditorDlg.folder = pdfTools.normalizePath(selectedFolder.toString())
            bookEditorDlg.total = info.pageCount
            bookEditorDlg.loadPage(0)
            bookEditorDlg.open()
        }
    }
    Dialog {
        id: bookRecoverDlg
        property string folder: ""
        title: tx("book.recover_photos")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: tx("book.recover_photos_note"); wrapMode: Text.WordWrap; width: 380 }
        onAccepted: {
            pdfTools.resumeBook(folder)
        }
    }
    Dialog {
        id: bookExportOptions
        property int outputCount: 0
        property string format: "docx"
        property bool paged: format.endsWith("pdf") || format.endsWith("docx")
        property bool word: format.endsWith("docx")
        property bool webBook: format === "html" || format === "epub"
        property var publication: ({})
        title: tx("book.export_options")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.NoButton
        function begin(kind) {
            format = kind
            publication = ({})
            omitMargins.checked=false
            requireReviewed.checked=false
            outputCount = pdfTools.bookExportOrder(bookEditorDlg.folder).length
            if (!outputCount) { bookOutputOrderDlg.begin(); return }
            rangeStart.value = 1
            rangeEnd.value = outputCount
            open()
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.output_range_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 350 }
            Label { text:tx("book.external_export_note"); visible:Qt.platform.os==="android"; wrapMode:Text.WordWrap; Layout.preferredWidth:350 }
            Button { text: tx("book.output_order"); onClicked: { bookExportOptions.close(); bookOutputOrderDlg.begin() } }
            RowLayout {
                Label { text: tx("book.first_page") }
                SpinBox { id: rangeStart; from: 1; to: Math.max(1, bookExportOptions.outputCount); editable: true }
                Label { text: tx("book.last_page") }
                SpinBox { id: rangeEnd; from: 1; to: Math.max(1, bookExportOptions.outputCount); editable: true }
            }
            Button {
                text: tx("book.export_preflight")
                visible: bookExportOptions.format!=="zip"
                enabled: !pdfTools.busy && rangeStart.value<=rangeEnd.value
                onClicked: pdfTools.startBookExportReadiness(bookEditorDlg.folder,rangeStart.value,rangeEnd.value)
            }
            CheckBox { id: requireReviewed; text: tx("book.require_reviewed"); visible: bookExportOptions.format!=="zip" }
            Button { text: tx("book.metadata"); visible: bookExportOptions.format !== "zip"; onClicked: bookMetadataDlg.open() }
            Button { text: tx("book.publication_options"); visible: bookExportOptions.word || bookExportOptions.webBook; onClicked: bookPublicationDlg.open() }
            CheckBox { id: exportProcessedImages; text: tx("book.export_processed_images"); visible: bookExportOptions.format === "zip"; checked: false }
            Label { text: tx("book.export_images_note"); visible: bookExportOptions.format === "zip"; wrapMode: Text.WordWrap; Layout.preferredWidth: 350 }
            Label { text: tx("book.paper"); visible: bookExportOptions.paged }
            ComboBox {
                id: exportOrientation
                visible: bookExportOptions.paged
                model: [tx("book.portrait"),tx("book.landscape")]
                Layout.fillWidth: true
            }
            ComboBox {
                id: exportPaper
                visible: bookExportOptions.paged
                model: ["A4", "A5", "A3", tx("book.custom_paper")]
                Layout.fillWidth: true
            }
            RowLayout {
                visible: bookExportOptions.paged && exportPaper.currentIndex === 3
                Label { text: tx("book.paper_width") }
                SpinBox { id: exportWidth; from: 100; to: 500; value: 210; editable: true }
                Label { text: tx("book.paper_height") }
                SpinBox { id: exportHeight; from: 100; to: 700; value: 297; editable: true }
            }
            RowLayout {
                visible: bookExportOptions.paged
                Label { text: tx("book.margin") }
                SpinBox { id: exportMargin; from: 5; to: 40; value: 18; editable: true }
            }
            CheckBox { id: exportCleanEdition; text: tx("book.clean_edition"); visible: bookExportOptions.format !== "txt" && bookExportOptions.format !== "zip" }
            Label { text: tx("book.clean_edition_note"); visible: exportCleanEdition.visible && exportCleanEdition.checked; wrapMode: Text.WordWrap; Layout.preferredWidth: 350 }
            CheckBox { id: exportMono; text: tx("book.monochrome"); visible: bookExportOptions.format !== "txt" }
            CheckBox { id: omitMargins; text: tx("book.omit_margins"); visible: bookExportOptions.format !== "zip"; checked: false }
            Label { text: tx("book.omit_margins_note"); visible: omitMargins.visible && omitMargins.checked; wrapMode: Text.WordWrap; Layout.preferredWidth: 350 }
            CheckBox { id: exportFlow; text: tx("book.continuous_flow"); visible: bookExportOptions.format !== "zip"; checked: false }
            Label { text: tx("book.flow_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 350; visible: exportFlow.visible && exportFlow.checked }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.continue")
                enabled: rangeStart.value <= rangeEnd.value
                onClicked: {
                    var papers = ["A4", "A5", "A3", "custom"]
                    bookExportDlg.format = bookExportOptions.format
                    bookExportDlg.bookExportSettings = {
                        first: rangeStart.value, last: rangeEnd.value,
                        paper: bookExportOptions.paged ? papers[exportPaper.currentIndex] : "A4",
                        width: exportWidth.value, height: exportHeight.value,
                        margin: bookExportOptions.paged ? exportMargin.value : 18,
                        monochrome: exportMono.checked && bookExportOptions.format !== "txt",
                        pageBreaks: !exportFlow.checked,
                        orientation: bookExportOptions.paged && exportOrientation.currentIndex === 1 ? "landscape" : "portrait",
                        cleanEdition: exportCleanEdition.visible && exportCleanEdition.checked,
                        processedImages: exportProcessedImages.visible && exportProcessedImages.checked,
                        omitMargins: omitMargins.visible && omitMargins.checked,
                        requireReviewed: requireReviewed.visible && requireReviewed.checked
                    }
                    var combined = bookExportDlg.bookExportSettings
                    var extra = bookExportOptions.publication
                    for (var key in extra) combined[key] = extra[key]
                    bookExportDlg.bookExportSettings = combined
                    bookExportOptions.close()
                    bookExportDlg.open()
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookExportOptions.close() }
        }
    }
    Dialog {
        id: bookExportCheckDlg
        property var exportCheckResults: ({})
        title: tx("book.export_preflight")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width-50,650)
        height: Math.min(win.height-50,580)
        standardButtons: Dialog.Close
        function reasonLabel(code) {
            var keys={missing:"book.not_processed",invalid:"book.overview_invalid",
                unreviewed:"book.overview_unreviewed",blank:"book.review_empty",
                low:"book.preflight_low",staleLayout:"book.preflight_layout",
                flagged:"book.preflight_flagged",processedMissing:"book.preflight_processed"}
            return tx(keys[code] || "book.overview_invalid")
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.preflight_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label {
                visible: bookExportCheckDlg.exportCheckResults.count!==undefined
                text: visible?tx("book.preflight_counts",[bookExportCheckDlg.exportCheckResults.count,
                    bookExportCheckDlg.exportCheckResults.reviewed,bookExportCheckDlg.exportCheckResults.missing,
                    bookExportCheckDlg.exportCheckResults.invalid,bookExportCheckDlg.exportCheckResults.blank,
                    bookExportCheckDlg.exportCheckResults.low,bookExportCheckDlg.exportCheckResults.staleLayout,
                    bookExportCheckDlg.exportCheckResults.flagged,bookExportCheckDlg.exportCheckResults.processedMissing,
                    bookExportCheckDlg.exportCheckResults.figurePages]):""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            ListView {
                id: exportIssueList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookExportCheckDlg.exportCheckResults.issues || []
                delegate: ItemDelegate {
                    required property var modelData
                    width: exportIssueList.width
                    contentItem: Label {
                        text: tx("book.overview_page",[modelData.source,modelData.output])+" — "+
                            modelData.reasons.map(function(code){return bookExportCheckDlg.reasonLabel(code)}).join(" · ")
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                    onClicked: {
                        if (pdfTools.busy || !bookEditorDlg.savePage()) return
                        bookExportCheckDlg.close()
                        bookExportOptions.close()
                        bookEditorDlg.loadPage(modelData.source-1)
                    }
                }
            }
        }
    }
    Dialog {
        id: bookScanProfileDlg
        property var profile: ({})
        title: tx("book.scan_profile")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            initialEnhancement.currentIndex = profile.defaultEnhancement || 0
            initialSegmentation.currentIndex = Math.max(0, [3,6,11].indexOf(profile.defaultSegmentation || 3))
            initialBow.checked = !!profile.autoBow
            initialQuality.checked = !!profile.qualityReview
        }
        ColumnLayout {
            Label { text: tx("book.scan_profile_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Label { text: tx("book.enhancement") }
            ComboBox {
                id: initialEnhancement
                Layout.fillWidth: true
                model: [tx("book.enhance_none"),tx("book.enhance_denoise"),tx("book.enhance_sharp"),
                    tx("book.enhance_binary"),tx("book.enhance_contrast"),tx("book.enhance_color_sharp"),tx("book.enhance_color_light"),tx("book.enhance_faint"),tx("book.enhance_edges"),tx("book.enhance_negative")]
            }
            Label { text: tx("book.enhance_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Label { text: tx("book.ocr_mode") }
            ComboBox {
                id: initialSegmentation
                Layout.fillWidth: true
                model: [tx("book.profile_auto"),tx("book.profile_block"),tx("book.profile_sparse")]
            }
            CheckBox { id: initialBow; text: tx("book.bow_auto") }
            CheckBox { id: initialQuality; text: tx("book.quality_check") }
            Label { text: tx("book.quality_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
        }
        onAccepted: profile = {defaultEnhancement:initialEnhancement.currentIndex,
            defaultSegmentation:[3,6,11][initialSegmentation.currentIndex],autoBow:initialBow.checked,
            qualityReview:initialQuality.checked}
    }
    Dialog {
        id: bookPublicationDlg
        title: tx("book.publication_options")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            var p = bookExportOptions.publication
            runningHeader.checked = !!p.runningHeader
            runningHeaderText.text = p.headerText || ""
            runningHeaderAlign.currentIndex = Math.max(0, ["center","left","right"].indexOf(p.headerAlign || "center"))
            runningFooter.checked = !!p.pageNumbers
            runningFooterAlign.currentIndex = Math.max(0, ["center","left","right"].indexOf(p.footerAlign || "center"))
            runningStart.value = p.pageStart || 1
            runningFormat.currentIndex = Math.max(0, ["decimal","lowerRoman","upperRoman"].indexOf(p.numberFormat || "decimal"))
            htmlContents.checked = !!p.contents
            sourceLabels.checked = !!p.sourceLabels
            readingDirection.currentIndex = Math.max(0, ["auto","rtl","ltr"].indexOf(p.readingDirection || "auto"))
            publicationLanguage.currentIndex = Math.max(0, ["auto","ar","en","und"].indexOf(p.documentLanguage || "auto"))
        }
        ColumnLayout {
            CheckBox { id: runningHeader; text: tx("book.running_header"); visible: bookExportOptions.word }
            TextField { id: runningHeaderText; placeholderText: tx("book.running_header_text"); maximumLength: 160; visible: runningHeader.visible && runningHeader.checked; Layout.fillWidth: true }
            ComboBox { id: runningHeaderAlign; visible: runningHeaderText.visible; model: [tx("book.pub_center"),tx("book.pub_left"),tx("book.pub_right")]; Layout.fillWidth: true }
            CheckBox { id: runningFooter; text: tx("book.running_footer"); visible: bookExportOptions.word }
            RowLayout {
                visible: runningFooter.visible && runningFooter.checked
                Label { text: tx("book.number_start") }
                SpinBox { id: runningStart; from: 1; to: 9999; value: 1; editable: true }
                ComboBox { id: runningFormat; model: ["1, 2, 3","i, ii, iii","I, II, III"] }
            }
            ComboBox { id: runningFooterAlign; visible: runningFooter.visible && runningFooter.checked; model: [tx("book.pub_center"),tx("book.pub_left"),tx("book.pub_right")]; Layout.fillWidth: true }
            Label { text: tx("book.running_note"); visible: bookExportOptions.word; wrapMode: Text.WordWrap; Layout.preferredWidth: 360 }
            CheckBox { id: htmlContents; text: tx("book.html_contents"); visible: bookExportOptions.format === "html" }
            CheckBox { id: sourceLabels; text: tx("book.source_labels"); visible: bookExportOptions.webBook }
            Label { text: tx("book.reading_direction"); visible: bookExportOptions.webBook }
            ComboBox { id: readingDirection; visible: bookExportOptions.webBook; model: [tx("book.ocr_keep"),tx("book.pub_rtl"),tx("book.pub_ltr")]; Layout.fillWidth: true }
            Label { text: tx("book.publication_language"); visible: bookExportOptions.webBook }
            ComboBox { id: publicationLanguage; visible: bookExportOptions.webBook; model: [tx("book.project_language"),tx("book.lang_ar"),tx("book.lang_en"),tx("book.script_unknown")]; Layout.fillWidth: true }
        }
        onAccepted: {
            bookExportOptions.publication = {
                runningHeader: bookExportOptions.word && runningHeader.checked,
                headerText: runningHeaderText.text,
                headerAlign: ["center","left","right"][runningHeaderAlign.currentIndex],
                pageNumbers: bookExportOptions.word && runningFooter.checked,
                footerAlign: ["center","left","right"][runningFooterAlign.currentIndex],
                pageStart: runningStart.value,
                numberFormat: ["decimal","lowerRoman","upperRoman"][runningFormat.currentIndex],
                contents: bookExportOptions.format === "html" && htmlContents.checked,
                sourceLabels: bookExportOptions.webBook && sourceLabels.checked,
                readingDirection: ["auto","rtl","ltr"][readingDirection.currentIndex],
                documentLanguage: ["auto","ar","en","und"][publicationLanguage.currentIndex]
            }
        }
    }
    Dialog {
        id: bookMetadataDlg
        title: tx("book.metadata")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            var info=pdfTools.bookInfo(bookEditorDlg.folder)
            var fields=info.bookMetadata || {}
            bookTitleField.text=fields.title || ""
            bookAuthorField.text=fields.author || ""
            bookSubjectField.text=fields.subject || ""
        }
        ColumnLayout {
            Label { text: tx("book.metadata_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 350 }
            TextField { id: bookTitleField; placeholderText: tx("book.metadata_title"); maximumLength: 160; Layout.fillWidth: true }
            TextField { id: bookAuthorField; placeholderText: tx("book.metadata_author"); maximumLength: 160; Layout.fillWidth: true }
            TextField { id: bookSubjectField; placeholderText: tx("book.metadata_subject"); maximumLength: 512; Layout.fillWidth: true }
        }
        onAccepted: pdfTools.saveBookMetadata(bookEditorDlg.folder, {title:bookTitleField.text,author:bookAuthorField.text,subject:bookSubjectField.text})
    }
    Dialog {
        id: bookOutputOrderDlg
        title: tx("book.output_order")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 50, 640)
        height: Math.min(win.height - 50, 600)
        standardButtons: Dialog.NoButton
        property var rows: []
        property int selected: 0
        function begin() {
            var order = pdfTools.bookExportOrder(bookEditorDlg.folder)
            var items = [], included = Object.create(null)
            for (var i = 0; i < order.length; ++i) { items.push({page: order[i], include: true}); included[order[i]] = true }
            for (var j = 0; j < bookEditorDlg.total; ++j) if (!included[j]) items.push({page: j, include: false})
            rows = items
            selected = 0
            open()
        }
        function resetOrder() {
            var items = []
            for (var i = 0; i < bookEditorDlg.total; ++i) items.push({page: i, include: true})
            rows = items
            selected = 0
        }
        function move(delta) {
            var next = selected + delta
            if (next < 0 || next >= rows.length) return
            var items = rows.slice()
            var item = items.splice(selected, 1)[0]
            items.splice(next, 0, item)
            rows = items
            selected = next
            outputOrderList.positionViewAtIndex(next, ListView.Contain)
        }
        function toggle() {
            if (!rows.length) return
            var items = rows.slice(), old = items[selected]
            items[selected] = {page: old.page, include: !old.include}
            rows = items
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.output_order_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ListView {
                id: outputOrderList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookOutputOrderDlg.rows
                currentIndex: bookOutputOrderDlg.selected
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: outputOrderList.width
                    highlighted: index === bookOutputOrderDlg.selected
                    text: (index + 1) + ". " + tx("book.output_source_page", [modelData.page + 1]) +
                          (modelData.include ? "" : " — " + tx("book.output_excluded"))
                    onClicked: bookOutputOrderDlg.selected = index
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Button { text: tx("book.move_up"); enabled: bookOutputOrderDlg.selected > 0; onClicked: bookOutputOrderDlg.move(-1) }
                Button { text: tx("book.move_down"); enabled: bookOutputOrderDlg.selected + 1 < bookOutputOrderDlg.rows.length; onClicked: bookOutputOrderDlg.move(1) }
                Button { text: tx("book.output_toggle"); enabled: bookOutputOrderDlg.rows.length > 0; onClicked: bookOutputOrderDlg.toggle() }
                Button { text: tx("book.output_reset"); onClicked: bookOutputOrderDlg.resetOrder() }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.save")
                enabled: !pdfTools.busy && bookOutputOrderDlg.rows.some(function(row) { return row.include })
                onClicked: {
                    var order = []
                    for (var i = 0; i < bookOutputOrderDlg.rows.length; ++i)
                        if (bookOutputOrderDlg.rows[i].include) order.push(bookOutputOrderDlg.rows[i].page)
                    if (pdfTools.saveBookExportOrder(bookEditorDlg.folder, order)) bookOutputOrderDlg.close()
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookOutputOrderDlg.close() }
        }
    }
    FileDialog {
        id: bookAppendImagesDlg
        title: tx("book.append_images")
        fileMode: FileDialog.OpenFiles
        nameFilters: [tx("file.image_filter")]
        onAccepted: {
            var paths = []
            for (var i = 0; i < selectedFiles.length; ++i) paths.push(selectedFiles[i].toString())
            bookInputMode = "append-images"
            pdfTools.startInspectBookImages(paths)
        }
    }
    FolderDialog {
        id: bookAppendFolderDlg
        title: tx("book.append_folder")
        onAccepted: {
            bookInputMode = "append-images"
            pdfTools.startInspectBookFolder(selectedFolder.toString())
        }
    }
    FileDialog {
        id: bookAppendArchiveDlg
        title: tx("book.append_archive")
        fileMode: FileDialog.OpenFile
        nameFilters: [tx("book.archive_filter")]
        onAccepted: {
            bookInputMode = "append-archive"
            pdfTools.startInspectBookZip(selectedFile.toString())
        }
    }
    Dialog {
        id: bookAppendImagesOptions
        title: tx("book.append_images")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: appendSpread.currentIndex = 0
        ColumnLayout {
            Label { text: tx("book.append_images_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            ComboBox {
                id: appendSpread
                Layout.fillWidth: true
                model: [tx("book.spread_none"), tx("book.spread_ltr"), tx("book.spread_rtl"),
                        tx("book.spread_auto_ltr"), tx("book.spread_auto_rtl")]
            }
        }
        onAccepted: {
            var archived = bookInputMode === "append-archive"
            var started = false
            if (bookEditorDlg.savePage()) {
                started = archived
                    ? pdfTools.startAppendBookReviewedZip(bookEditorDlg.folder, bookInputImages, appendSpread.currentIndex)
                    : pdfTools.startAppendBookImages(bookEditorDlg.folder, bookInputImages, appendSpread.currentIndex)
            }
            if (started) bookEditorDlg.close()
            else pdfTools.discardBookZipReview()
            bookInputImages = []
        }
        onRejected: {
            pdfTools.discardBookZipReview()
            bookInputImages = []
        }
    }
    FileDialog {
        id: bookAppendDlg
        title: tx("book.append")
        fileMode: FileDialog.OpenFile
        nameFilters: [tx("file.pdf_filter")]
        onAccepted: {
            if (pdfTools.startAppendBookPdf(bookEditorDlg.folder, selectedFile.toString()))
                bookEditorDlg.close()
        }
    }
    FileDialog {
        id: bookExportDlg
        property string format: "docx"
        property var bookExportSettings: ({})
        title: tx("book.export")
        fileMode: FileDialog.SaveFile
        defaultSuffix: format.indexOf("structured-") === 0 ? format.substring(11) : format
        nameFilters: format.endsWith("docx") ? [tx("book.docx_filter")] :
                     format.endsWith("pdf") ? [tx("file.pdf_filter")] :
                     format === "html" ? [tx("book.html_filter")] :
                     format === "epub" ? [tx("book.epub_filter")] :
                     format === "odt" ? [tx("book.odt_filter")] :
                     format === "zip" ? [tx("book.image_zip_filter")] : [tx("book.txt_filter")]
        onAccepted: pdfTools.startBookExport(bookEditorDlg.folder, selectedFile.toString(), format, bookExportSettings)
    }
    Dialog {
        id: bookFigureDlg
        property var corners: []
        property int selectedFigure: 0
        property var proposals: []
        property int proposalIndex: 0
        property bool proposalChecked: false
        property var savedFigures: bookEditorDlg.pageData.figures || []
        function showProposal() {
            if (proposals.length === 0) return
            var r = proposals[proposalIndex]
            corners = [r[0], r[1], r[0]+r[2], r[1]+r[3]]
        }
        function persist(items, selected) {
            if (pdfTools.saveBookFigures(bookEditorDlg.folder, bookEditorDlg.index, items)) {
                corners = []
                bookEditorDlg.loadPage(bookEditorDlg.index)
                selectedFigure = Math.max(0, Math.min(selected, items.length - 1))
                figureOverlay.requestPaint()
            }
        }
        function moveFigure(delta) {
            var next = selectedFigure + delta
            if (next < 0 || next >= savedFigures.length) return
            var items = savedFigures.slice()
            var item = items.splice(selectedFigure, 1)[0]
            items.splice(next, 0, item)
            persist(items,next)
        }
        function currentRect() {
            var p = corners
            return [Math.min(p[0],p[2]),Math.min(p[1],p[3]),Math.abs(p[0]-p[2]),Math.abs(p[1]-p[3])]
        }
        title: tx("book.figure_or_region")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 60, 780)
        height: Math.min(win.height - 60, 680)
        standardButtons: Dialog.NoButton
        onOpened: { corners = []; selectedFigure = 0; proposals = []; proposalIndex = 0; proposalChecked = false }
        onSelectedFigureChanged: figureOverlay.requestPaint()
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.figure_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.figure_count", [bookFigureDlg.savedFigures.length]) }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    text: tx("book.figure_suggest")
                    enabled: !pdfTools.busy && figureImage.status === Image.Ready && bookFigureDlg.savedFigures.length < 16
                    onClicked: {
                        bookFigureDlg.proposals = pdfTools.bookSuggestedFigures(bookEditorDlg.folder,bookEditorDlg.index)
                        bookFigureDlg.proposalIndex = 0
                        bookFigureDlg.proposalChecked = true
                        bookFigureDlg.showProposal()
                    }
                }
                Button {
                    text: tx("book.figure_next_suggestion")
                    enabled: bookFigureDlg.proposals.length > 1
                    onClicked: {
                        bookFigureDlg.proposalIndex = (bookFigureDlg.proposalIndex + 1) % bookFigureDlg.proposals.length
                        bookFigureDlg.showProposal()
                    }
                }
            }
            Label { text: tx("book.figure_suggest_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.figure_no_suggestion"); visible: bookFigureDlg.proposalChecked && bookFigureDlg.proposals.length === 0; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                Label { text: tx("book.figure_selected") }
                SpinBox {
                    from: 1
                    to: Math.max(1, bookFigureDlg.savedFigures.length)
                    value: bookFigureDlg.selectedFigure + 1
                    enabled: bookFigureDlg.savedFigures.length > 0
                    onValueModified: bookFigureDlg.selectedFigure = value - 1
                }
                Button { text: tx("book.move_up"); enabled: !pdfTools.busy && bookFigureDlg.selectedFigure > 0; onClicked: bookFigureDlg.moveFigure(-1) }
                Button { text: tx("book.move_down"); enabled: !pdfTools.busy && bookFigureDlg.selectedFigure + 1 < bookFigureDlg.savedFigures.length; onClicked: bookFigureDlg.moveFigure(1) }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Image {
                    id: figureImage
                    anchors.fill: parent
                    source: bookFigureDlg.visible ? bookEditorDlg.pageData.preview || "" : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
                Canvas {
                    id: figureOverlay
                    anchors.fill: parent
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        var w = figureImage.paintedWidth, h = figureImage.paintedHeight
                        var dx = (width-w)/2, dy = (height-h)/2
                        ctx.lineWidth = 2
                        ctx.strokeStyle = "#16803c"
                        var saved = bookEditorDlg.pageData.figures || []
                        for (var i = 0; i < saved.length; ++i) {
                            var r = saved[i]
                            ctx.strokeStyle = i === bookFigureDlg.selectedFigure ? "#d97706" : "#16803c"
                            ctx.strokeRect(dx+r[0]*w, dy+r[1]*h, r[2]*w, r[3]*h)
                        }
                        var p = bookFigureDlg.corners
                        ctx.strokeStyle = "#2563eb"
                        if (p.length === 2) ctx.strokeRect(dx+p[0]*w-3,dy+p[1]*h-3,6,6)
                        if (p.length === 4) ctx.strokeRect(dx+Math.min(p[0],p[2])*w,dy+Math.min(p[1],p[3])*h,
                            Math.abs(p[0]-p[2])*w,Math.abs(p[1]-p[3])*h)
                    }
                    Connections {
                        target: bookFigureDlg
                        function onCornersChanged() { figureOverlay.requestPaint() }
                    }
                    Connections {
                        target: bookEditorDlg
                        function onPageDataChanged() { figureOverlay.requestPaint() }
                    }
                    Connections {
                        target: figureImage
                        function onPaintedWidthChanged() { figureOverlay.requestPaint() }
                        function onPaintedHeightChanged() { figureOverlay.requestPaint() }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: figureImage.status === Image.Ready
                    onClicked: function(mouse) {
                        var w = figureImage.paintedWidth, h = figureImage.paintedHeight
                        if (w <= 0 || h <= 0) return
                        var x = (mouse.x-(width-w)/2)/w, y = (mouse.y-(height-h)/2)/h
                        if (x < 0 || y < 0 || x > 1 || y > 1) return
                        bookFigureDlg.corners = bookFigureDlg.corners.length === 2 ?
                            bookFigureDlg.corners.concat([x,y]) : [x,y]
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.figure_add")
                enabled: bookFigureDlg.corners.length === 4 && !pdfTools.busy
                onClicked: {
                    var p = bookFigureDlg.corners
                    var rect = [Math.min(p[0],p[2]),Math.min(p[1],p[3]),Math.abs(p[0]-p[2]),Math.abs(p[1]-p[3])]
                    if (pdfTools.addBookFigure(bookEditorDlg.folder, bookEditorDlg.index, rect)) {
                        bookFigureDlg.corners = []
                        bookFigureDlg.proposals = []
                        bookFigureDlg.proposalChecked = false
                        bookEditorDlg.loadPage(bookEditorDlg.index)
                    }
                }
            }
            Button {
                text: tx("book.region_ocr")
                enabled: bookFigureDlg.corners.length === 4 && !pdfTools.busy
                onClicked: {
                    if (!requireProvider("tesseract") || !bookEditorDlg.savePage()) return
                    var p = bookFigureDlg.corners
                    var rect = [Math.min(p[0],p[2]),Math.min(p[1],p[3]),Math.abs(p[0]-p[2]),Math.abs(p[1]-p[3])]
                    if (pdfTools.startBookRegionOcr(bookEditorDlg.folder,bookEditorDlg.index,rect)) bookFigureDlg.close()
                }
            }
            Button {
                text: tx("book.figure_replace_selected")
                enabled: bookFigureDlg.corners.length === 4 && bookFigureDlg.savedFigures.length > 0 && !pdfTools.busy
                onClicked: {
                    var items = bookFigureDlg.savedFigures.slice()
                    items[bookFigureDlg.selectedFigure] = bookFigureDlg.currentRect()
                    bookFigureDlg.persist(items,bookFigureDlg.selectedFigure)
                }
            }
            Button {
                text: tx("book.figure_remove_selected")
                enabled: bookFigureDlg.savedFigures.length > 0 && !pdfTools.busy
                onClicked: {
                    var items = bookFigureDlg.savedFigures.slice()
                    items.splice(bookFigureDlg.selectedFigure,1)
                    bookFigureDlg.persist(items,bookFigureDlg.selectedFigure)
                }
            }
            Button { text: tx("dialog.close"); onClicked: bookFigureDlg.close() }
        }
    }
    Dialog {
        id: bookRegionResultDlg
        title: tx("book.region_ocr")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 50, 650)
        height: Math.min(win.height - 50, 440)
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.region_review_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea { id: bookRegionResult; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.region_insert")
                enabled: bookRegionResult.text.length > 0 && !bookText.readOnly && !pdfTools.busy
                onClicked: {
                    var start = bookText.selectionStart
                    var end = bookText.selectionEnd
                    if (end > start) bookText.remove(start,end)
                    bookText.insert(start,bookRegionResult.text)
                    bookRegionResultDlg.close()
                }
            }
            Button { text: tx("dialog.close"); onClicked: bookRegionResultDlg.close() }
        }
    }
    Dialog {
        id: bookGeometryDlg
        property var points: []
        property bool noSuggestion: false
        title: tx("book.geometry")
        anchors.centerIn: parent
        width: Math.min(win.width - 60, 850)
        height: Math.min(win.height - 60, 720)
        modal: true
        standardButtons: Dialog.NoButton
        function begin() {
            points = []
            noSuggestion = false
            open()
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.geometry_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.geometry_count", [bookGeometryDlg.points.length / 2]); Layout.fillWidth: true }
            Label { text: tx("book.no_geometry_suggestion"); visible: bookGeometryDlg.noSuggestion; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Item {
                id: geometryArea
                Layout.fillWidth: true
                Layout.fillHeight: true
                Image {
                    id: geometryImage
                    anchors.fill: parent
                    source: bookGeometryDlg.visible ? bookEditorDlg.pageData.preview : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
                Canvas {
                    anchors.fill: parent
                    id: geometryOverlay
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        var p = bookGeometryDlg.points
                        var w = geometryImage.paintedWidth
                        var h = geometryImage.paintedHeight
                        var left = (width - w) / 2
                        var top = (height - h) / 2
                        ctx.strokeStyle = "#2563eb"
                        ctx.fillStyle = "#2563eb"
                        ctx.lineWidth = 3
                        ctx.beginPath()
                        for (var i = 0; i < p.length; i += 2) {
                            var x = left + p[i] * w
                            var y = top + p[i + 1] * h
                            if (i === 0) ctx.moveTo(x, y)
                            else ctx.lineTo(x, y)
                        }
                        if (p.length === 8) ctx.closePath()
                        ctx.stroke()
                        for (var j = 0; j < p.length; j += 2) {
                            ctx.beginPath()
                            ctx.arc(left + p[j] * w, top + p[j + 1] * h, 6, 0, Math.PI * 2)
                            ctx.fill()
                        }
                    }
                    Connections {
                        target: bookGeometryDlg
                        function onPointsChanged() { geometryOverlay.requestPaint() }
                    }
                    Connections {
                        target: geometryImage
                        function onPaintedWidthChanged() { geometryOverlay.requestPaint() }
                        function onPaintedHeightChanged() { geometryOverlay.requestPaint() }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: geometryImage.status === Image.Ready && bookGeometryDlg.points.length < 8
                    onClicked: function(mouse) {
                        var w = geometryImage.paintedWidth
                        var h = geometryImage.paintedHeight
                        if (w <= 0 || h <= 0) return
                        var x = (mouse.x - (width - w) / 2) / w
                        var y = (mouse.y - (height - h) / 2) / h
                        if (x < 0 || x > 1 || y < 0 || y > 1) return
                        bookGeometryDlg.points = bookGeometryDlg.points.concat([x, y])
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.suggest_geometry")
                enabled: !pdfTools.busy
                onClicked: {
                    var proposed = pdfTools.bookSuggestedCorners(bookEditorDlg.folder, bookEditorDlg.index)
                    bookGeometryDlg.noSuggestion = proposed.length !== 8
                    if (proposed.length === 8) bookGeometryDlg.points = proposed
                }
            }
            Button { text: tx("book.geometry_reset"); onClicked: { bookGeometryDlg.points = []; bookGeometryDlg.noSuggestion = false } }
            Button {
                text: tx("book.geometry_apply")
                enabled: bookGeometryDlg.points.length === 8 && !pdfTools.busy
                onClicked: {
                    if (!bookEditorDlg.savePage() || (bookEditorDlg.pageData.textSource!=="embedded" && !requireProvider("tesseract"))) return
                    if (pdfTools.recognizeBookPageAgain(bookEditorDlg.folder, bookEditorDlg.index, bookGeometryDlg.points, 0, -1, false, -1, 999, "")) {
                        bookGeometryDlg.close()
                        bookEditorDlg.close()
                    }
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookGeometryDlg.close() }
        }
    }
    Dialog {
        id: bookSearchDlg
        property var searchResults: ({})
        title: tx("book.search_all")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 50, 720)
        height: Math.min(win.height - 50, 580)
        standardButtons: Dialog.NoButton
        function search() {
            if (pdfTools.busy || bookSearchNeedle.text.trim().length === 0) return
            searchResults = ({})
            pdfTools.startBookSearch(bookEditorDlg.folder, bookSearchNeedle.text, bookSearchCase.checked,bookSearchWhole.checked)
        }
        ColumnLayout {
            anchors.fill: parent
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: bookSearchNeedle
                    Layout.fillWidth: true
                    maximumLength: 256
                    placeholderText: tx("book.find")
                    onAccepted: bookSearchDlg.search()
                }
                CheckBox { id: bookSearchCase; text: tx("book.search_case") }
                CheckBox { id: bookSearchWhole; text: tx("book.whole_word") }
                Button {
                    text: tx("book.search_all")
                    enabled: bookSearchNeedle.text.trim().length > 0 && !pdfTools.busy
                    onClicked: bookSearchDlg.search()
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: bookSearchDlg.searchResults.total !== undefined
                text: tx("book.search_coverage", [bookSearchDlg.searchResults.recognized || 0, bookSearchDlg.searchResults.total || 0])
            }
            Label { text: tx("book.search_limit"); visible: !!bookSearchDlg.searchResults.truncated; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ListView {
                id: bookSearchList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookSearchDlg.searchResults.hits || []
                delegate: ItemDelegate {
                    required property var modelData
                    width: bookSearchList.width
                    contentItem: Label {
                        text: (modelData.index + 1) + " — " + modelData.excerpt
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                    }
                    onClicked: {
                        bookEditorDlg.loadPage(modelData.index)
                        if (bookEditorDlg.index === modelData.index) {
                            bookSearchDlg.close()
                            bookText.forceActiveFocus()
                            bookText.select(modelData.offset, modelData.offset + modelData.length)
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: bookSearchDlg.close() } }
    }
    Dialog {
        id: bookAuditDlg
        property var auditResults: ({})
        title: tx("book.audit")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 50, 650)
        height: Math.min(win.height - 50, 550)
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.audit_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx(bookAuditDlg.auditResults.sourceValid ? "book.audit_source_ok" : "book.audit_source_bad"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label {
                visible: !!bookAuditDlg.auditResults.originalsExpected
                text: tx(bookAuditDlg.auditResults.originalsValid ? "book.audit_originals_ok" : "book.audit_originals_bad",
                    [bookAuditDlg.auditResults.originalPhotoCount || 0, bookAuditDlg.auditResults.mappedOriginalPages || 0])
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookAuditDlg.auditResults.appendedPhotosExpected
                text: tx(bookAuditDlg.auditResults.appendedPhotosValid ? "book.audit_appended_ok" : "book.audit_appended_bad",
                    [bookAuditDlg.auditResults.appendedBatchCount || 0,
                     bookAuditDlg.auditResults.appendedPhotoCount || 0,
                     bookAuditDlg.auditResults.appendedPhotoPages || 0])
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                text: tx("book.audit_counts", [bookAuditDlg.auditResults.recognized || 0,
                    bookAuditDlg.auditResults.total || 0, bookAuditDlg.auditResults.missing || 0,
                    bookAuditDlg.auditResults.invalid || 0])
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label { text: tx(bookAuditDlg.auditResults.outputOrderValid ? "book.audit_order_ok" : "book.audit_order_bad"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.audit_limit"); visible: !!bookAuditDlg.auditResults.truncated }
            ListView {
                id: bookAuditList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookAuditDlg.auditResults.issues || []
                delegate: ItemDelegate {
                    required property var modelData
                    width: bookAuditList.width
                    text: (modelData.index + 1) + " — " + tx(modelData.reason)
                    onClicked: {
                        bookEditorDlg.loadPage(modelData.index)
                        bookAuditDlg.close()
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: bookAuditDlg.close() } }
    }
    Dialog {
        id: bookMarginsDlg
        property var marginResults: ({})
        title: tx("book.margin_candidates")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width-50,700)
        height: Math.min(win.height-50,600)
        standardButtons: Dialog.NoButton
        function begin() {
            marginFirst.value=Math.floor(bookEditorDlg.index/250)*250+1
            marginLast.value=Math.min(bookEditorDlg.total,marginFirst.value+249)
            marginResults=({})
            open()
        }
        function roleLabel(role) {
            return tx(role==="header"?"book.margin_header":role==="footer"?"book.margin_footer":"book.margin_number")
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.margin_candidates_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            RowLayout {
                Label { text: tx("book.first_page") }
                SpinBox { id: marginFirst; from: 1; to: Math.max(1,bookEditorDlg.total); editable: true }
                Label { text: tx("book.last_page") }
                SpinBox { id: marginLast; from: 1; to: Math.max(1,bookEditorDlg.total); editable: true }
                Button {
                    text: tx("book.margin_scan")
                    enabled: !pdfTools.busy && marginLast.value>=marginFirst.value && marginLast.value-marginFirst.value<250
                    onClicked: {
                        bookMarginsDlg.marginResults=({})
                        pdfTools.startBookMarginCandidates(bookEditorDlg.folder,marginFirst.value,marginLast.value)
                    }
                }
            }
            Label {
                visible: bookMarginsDlg.marginResults.eligible!==undefined
                text: visible ? tx("book.margin_counts",[bookMarginsDlg.marginResults.matches,bookMarginsDlg.marginResults.eligible]) : ""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label { text: tx("book.margin_limit"); visible: !!bookMarginsDlg.marginResults.truncated }
            ListView {
                id: marginList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookMarginsDlg.marginResults.rows || []
                delegate: ItemDelegate {
                    required property var modelData
                    width: marginList.width
                    contentItem: Label {
                        text: tx("book.margin_candidate_row",[modelData.index+1,modelData.region+1,
                            bookMarginsDlg.roleLabel(modelData.role),modelData.support,modelData.text])
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                    }
                    onClicked: {
                        if (pdfTools.busy || !bookEditorDlg.savePage()) return
                        bookEditorDlg.loadPage(modelData.index)
                        var page=bookEditorDlg.pageData
                        var regions=page.layout || []
                        if (bookEditorDlg.index!==modelData.index || modelData.region>=regions.length ||
                            (regions[modelData.region].text || "").trim()!==modelData.text ||
                            (!page.layoutEdited && (page.text!==page.originalText || !page.layoutMatchesText))) return
                        bookMarginsDlg.close()
                        bookLayoutDlg.begin(regions,modelData.region)
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: bookMarginsDlg.close() } }
    }
    Dialog {
        id: bookMemoDlg
        title: tx("book.page_memo")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.NoButton
        property int pageIndex: -1
        function begin(index) {
            var value = pdfTools.bookPageMemo(bookEditorDlg.folder,index)
            if (value.note === undefined) { showToast("book.error.save",[]); return }
            pageIndex=index
            memoBookmark.checked=value.bookmark
            memoPriority.currentIndex=value.priority
            memoNote.text=value.note
            open()
        }
        ColumnLayout {
            Label { text: tx("book.memo_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            CheckBox { id: memoBookmark; text: tx("book.bookmarked") }
            Label { text: tx("book.memo_priority") }
            ComboBox {
                id: memoPriority
                model: [tx("book.priority_normal"),tx("book.priority_medium"),tx("book.priority_high")]
                Layout.fillWidth: true
            }
            ScrollView {
                Layout.preferredWidth: 380
                Layout.preferredHeight: 140
                TextArea { id: memoNote; wrapMode: TextEdit.Wrap; placeholderText: tx("book.memo_placeholder") }
            }
            Label { text: memoNote.length + " / 1000" }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.save")
                enabled: !pdfTools.busy && memoNote.length<=1000
                onClicked: {
                    if (pdfTools.saveBookPageMemo(bookEditorDlg.folder,bookMemoDlg.pageIndex,
                        {note:memoNote.text,bookmark:memoBookmark.checked,priority:memoPriority.currentIndex})) {
                        bookMemoDlg.close()
                        if (bookOverviewDlg.visible) bookOverviewDlg.refresh()
                    }
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookMemoDlg.close() }
        }
    }
    Dialog {
        id: bookOverviewDlg
        title: tx("book.page_overview")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width-50,760)
        height: Math.min(win.height-50,650)
        standardButtons: Dialog.NoButton
        property var overviewResults: ({})
        property int first: 1
        property int batch: 250
        function refresh() {
            if (pdfTools.busy) return
            overviewResults=({})
            pdfTools.startBookPageOverview(bookEditorDlg.folder,first,Math.min(bookEditorDlg.total,first+batch-1),
                ["all","review","reviewed","missing","invalid","bookmarked","noted","priority","excluded"][overviewFilter.currentIndex],
                overviewPriority.checked)
        }
        function begin() {
            first=Math.floor(bookEditorDlg.index/batch)*batch+1
            overviewFilter.currentIndex=0
            overviewPriority.checked=false
            open()
            refresh()
        }
        function reason(row) {
            var list=[]
            if (row.missing) list.push(tx("book.not_processed"))
            else if (row.invalid) list.push(tx("book.overview_invalid"))
            else if (row.reviewed) list.push(tx("book.overview_reviewed"))
            else {
                if (row.manualReview) list.push(tx("book.lang_embedded"))
                if (row.low>0) list.push(tx("book.low",[row.low]))
                if (row.empty) list.push(tx("book.review_empty"))
                if (row.inferred) list.push(tx("book.review_inferred_table"))
                if (row.quality) list.push(tx("book.quality_flag"))
                if (row.geometry) list.push(tx("book.overview_geometry"))
                if (!list.length) list.push(tx("book.overview_unreviewed"))
            }
            return list.join(" · ")
        }
        ColumnLayout {
            anchors.fill: parent
            RowLayout {
                Button { text: tx("book.previous"); enabled: !pdfTools.busy && bookOverviewDlg.first>1; onClicked: { bookOverviewDlg.first=Math.max(1,bookOverviewDlg.first-bookOverviewDlg.batch); bookOverviewDlg.refresh() } }
                Label { text: tx("book.overview_range",[bookOverviewDlg.first,Math.min(bookEditorDlg.total,bookOverviewDlg.first+bookOverviewDlg.batch-1),bookEditorDlg.total]); Layout.fillWidth: true }
                Button { text: tx("book.next"); enabled: !pdfTools.busy && bookOverviewDlg.first+bookOverviewDlg.batch<=bookEditorDlg.total; onClicked: { bookOverviewDlg.first+=bookOverviewDlg.batch; bookOverviewDlg.refresh() } }
            }
            RowLayout {
                ComboBox {
                    id: overviewFilter
                    Layout.fillWidth: true
                    model: [tx("book.overview_all"),tx("book.review_queue"),tx("book.overview_reviewed"),tx("book.not_processed"),
                        tx("book.overview_invalid"),tx("book.bookmarked"),tx("book.overview_noted"),tx("book.memo_priority"),tx("book.overview_excluded")]
                    enabled: !pdfTools.busy
                    onActivated: bookOverviewDlg.refresh()
                }
                CheckBox { id: overviewPriority; text: tx("book.priority_first"); enabled: !pdfTools.busy; onToggled: bookOverviewDlg.refresh() }
                Button { text: tx("dialog.refresh"); enabled: !pdfTools.busy; onClicked: bookOverviewDlg.refresh() }
            }
            Label {
                visible: bookOverviewDlg.overviewResults.total!==undefined
                text: visible?tx("book.overview_counts",[bookOverviewDlg.overviewResults.reviewed,bookOverviewDlg.overviewResults.review,
                    bookOverviewDlg.overviewResults.missing,bookOverviewDlg.overviewResults.invalid,bookOverviewDlg.overviewResults.bookmarks,bookOverviewDlg.overviewResults.excluded]):""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            ListView {
                id: overviewList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookOverviewDlg.overviewResults.rows || []
                delegate: ItemDelegate {
                    required property var modelData
                    width: overviewList.width
                    contentItem: RowLayout {
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label {
                                text: tx("book.overview_page",[modelData.index+1,modelData.output?String(modelData.output):tx("book.overview_excluded")])+
                                    (modelData.bookmark?" ★":"")+(modelData.priority===2?" !":modelData.priority===1?" •":"")
                                font.bold: true
                                Layout.fillWidth: true
                            }
                            Label { text: bookOverviewDlg.reason(modelData); wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            Label { text: modelData.note; visible: text.length>0; textFormat: Text.PlainText; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                        }
                        Button { text: tx("book.page_memo"); enabled: !pdfTools.busy; onClicked: bookMemoDlg.begin(modelData.index) }
                    }
                    onClicked: {
                        if (pdfTools.busy || !bookEditorDlg.savePage()) return
                        bookEditorDlg.loadPage(modelData.index)
                        bookOverviewDlg.close()
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: bookOverviewDlg.close() } }
    }
    Dialog {
        id: bookReviewDlg
        property var pages: []
        title: tx("book.review_queue")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 50, 540)
        height: Math.min(win.height - 50, 580)
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.review_queue_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.review_clear"); visible: bookReviewDlg.pages.length === 0 }
            ListView {
                id: bookReviewList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: bookReviewDlg.pages
                delegate: ItemDelegate {
                    required property var modelData
                    width: bookReviewList.width
                    text: (modelData.index + 1) + " — " + (!modelData.processed ? tx("book.not_processed") :
                          modelData.orientationReview ? tx("book.orientation_review") :
                          modelData.bowReview ? tx("book.bow_review") :
                          modelData.qualityReview ? tx("book.quality_flag") :
                          modelData.cropped ? tx("book.auto_crop_review") :
                          modelData.empty ? tx("book.review_empty") :
                          modelData.manualReview ? tx("book.lang_embedded") :
                          modelData.inferredTable ? tx("book.review_inferred_table") : tx("book.low", [modelData.low]))
                    onClicked: {
                        bookEditorDlg.loadPage(modelData.index)
                        bookReviewDlg.close()
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: bookReviewDlg.close() } }
    }
    Dialog {
        id: bookScanPreviewDlg
        title: tx("book.filter_preview")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 36, 760)
        height: Math.min(win.height - 36, 580)
        property var comparison: ({})
        property int mode: 0
        function begin(selectedMode) {
            mode=selectedMode
            comparison=({})
            open()
        }
        onOpened: comparison=pdfTools.previewBookScanFilter(bookEditorDlg.folder,bookEditorDlg.index,mode)
        onClosed: comparison=({})
        ColumnLayout {
            anchors.fill: parent
            Label {
                text: tx("book.filter_preview_note")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !bookScanPreviewDlg.comparison.before || scanBefore.status===Image.Error || scanAfter.status===Image.Error
                text: tx("book.filter_preview_failed")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookScanPreviewDlg.comparison.before && !bookScanPreviewDlg.comparison.changed
                text: tx("book.filter_unchanged")
                wrapMode:Text.WordWrap
                Layout.fillWidth:true
            }
            RowLayout {
                Layout.fillWidth:true
                Layout.fillHeight:true
                ColumnLayout {
                    Layout.fillWidth:true
                    Layout.fillHeight:true
                    Label { text:tx("book.filter_before"); Layout.alignment:Qt.AlignHCenter }
                    Image {
                        id:scanBefore
                        Layout.fillWidth:true
                        Layout.fillHeight:true
                        cache:false
                        fillMode:Image.PreserveAspectFit
                        source:bookScanPreviewDlg.comparison.before || ""
                    }
                    Label {
                        property var quality:bookScanPreviewDlg.comparison.beforeQuality || ({})
                        visible:quality.contrast!==undefined
                        text:visible?tx("book.filter_metrics",[quality.contrast,quality.sparseContrast,quality.illuminationSpread]):""
                        wrapMode:Text.WordWrap
                        Layout.fillWidth:true
                    }
                }
                ColumnLayout {
                    Layout.fillWidth:true
                    Layout.fillHeight:true
                    Label { text:tx("book.filter_after"); Layout.alignment:Qt.AlignHCenter }
                    Image {
                        id:scanAfter
                        Layout.fillWidth:true
                        Layout.fillHeight:true
                        cache:false
                        fillMode:Image.PreserveAspectFit
                        source:bookScanPreviewDlg.comparison.after || ""
                    }
                    Label {
                        property var quality:bookScanPreviewDlg.comparison.afterQuality || ({})
                        visible:quality.contrast!==undefined
                        text:visible?tx("book.filter_metrics",[quality.contrast,quality.sparseContrast,quality.illuminationSpread]):""
                        wrapMode:Text.WordWrap
                        Layout.fillWidth:true
                    }
                }
            }
        }
        footer:DialogButtonBox {
            Button {text:tx("dialog.close");onClicked:bookScanPreviewDlg.close()}
        }
    }
    Dialog {
        id: bookRerunDlg
        property bool embedded: bookEditorDlg.pageData.textSource==="embedded"
        title: tx("book.rerun")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        ColumnLayout {
            Label { text: tx(bookRerunDlg.embedded?"book.embedded_geometry_note":"book.rerun_warning"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Label { text: tx("book.page_language"); visible:!bookRerunDlg.embedded }
            ComboBox {
                id: bookPageLanguage
                visible:!bookRerunDlg.embedded
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "code"
                model: [
                    {label: tx("book.ocr_keep"), code: ""},
                    {label: tx("book.project_language"), code: "project"},
                    {label: tx("book.lang_both"), code: "eng+ara"},
                    {label: tx("book.lang_ar"), code: "ara"},
                    {label: tx("book.lang_en"), code: "eng"},
                    {label: tx("book.lang_auto"), code: "auto"}
                ]
            }
            Label { text: tx("book.lang_auto_note"); visible: bookPageLanguage.currentValue === "auto"; wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Label { text: tx("book.ocr_mode"); visible:!bookRerunDlg.embedded }
            ComboBox {
                id: bookOcrMode
                visible:!bookRerunDlg.embedded
                Layout.fillWidth: true
                model: [tx("book.ocr_keep"), tx("book.ocr_auto"), tx("book.ocr_block"), tx("book.ocr_sparse")]
            }
            Label { text: tx("book.rotation") }
            ComboBox {
                id: bookRotation
                Layout.fillWidth: true
                model: [tx("book.ocr_keep"), "0°", "90°", "180°", "270°"].concat(bookRerunDlg.embedded?[]:[tx("book.orientation_auto")])
            }
            Label { text: tx("book.enhancement") }
            ComboBox {
                id: bookEnhance
                Layout.fillWidth: true
                model: [tx("book.ocr_keep"), tx("book.enhance_none"), tx("book.enhance_denoise"), tx("book.enhance_sharp"), tx("book.enhance_binary"), tx("book.enhance_contrast"), tx("book.enhance_color_sharp"),tx("book.enhance_color_light"),tx("book.enhance_faint"),tx("book.enhance_edges"),tx("book.enhance_negative")]
            }
            Label { text: tx("book.enhance_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            Button {
                text:tx("book.filter_preview")
                enabled:!pdfTools.busy
                onClicked:bookScanPreviewDlg.begin(bookEnhance.currentIndex===0 ?
                    (bookEditorDlg.pageData.enhancement || 0) : bookEnhance.currentIndex-1)
            }
            Label { text: tx("book.bow_note"); wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            RowLayout {
                CheckBox { id: keepBookBow; text: tx("book.ocr_keep"); checked: true; enabled: !autoBookBow.checked }
                SpinBox { id: bookBow; from: -8; to: 8; value: 0; editable: true; enabled: !keepBookBow.checked && !autoBookBow.checked }
            }
            CheckBox { id: autoBookBow; text: tx("book.bow_auto"); checked: false }
            Label { text: tx("book.bow_auto_note"); visible: autoBookBow.checked; wrapMode: Text.WordWrap; Layout.preferredWidth: 380 }
            CheckBox { id: bookResetCrop; text: tx("book.reset_crop"); Layout.fillWidth: true }
        }
        onOpened: {
            bookPageLanguage.currentIndex = 0
            bookOcrMode.currentIndex = 0
            bookRotation.currentIndex = 0
            bookResetCrop.checked = false
            bookEnhance.currentIndex = 0
            keepBookBow.checked = true
            autoBookBow.checked = false
            bookBow.value = bookEditorDlg.pageData.bow || 0
        }
        onAccepted: {
            var modes = [0, 3, 6, 11]
            var rotations = [-1, 0, 90, 180, 270, -2]
            if (bookEditorDlg.savePage() && (bookRerunDlg.embedded || requireProvider("tesseract")) &&
                pdfTools.recognizeBookPageAgain(bookEditorDlg.folder, bookEditorDlg.index, [], modes[bookOcrMode.currentIndex], rotations[bookRotation.currentIndex], bookResetCrop.checked, bookEnhance.currentIndex - 1, autoBookBow.checked ? 998 : (keepBookBow.checked ? 999 : bookBow.value), bookRerunDlg.embedded?"project":bookPageLanguage.currentValue))
                bookEditorDlg.close()
        }
    }
    Dialog {
        id: bookRestoreDlg
        title: tx("book.restore")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: tx("book.restore_warning"); wrapMode: Text.WordWrap; width: 380 }
        onAccepted: {
            if (bookEditorDlg.savePage() && pdfTools.restoreBookRevision(bookEditorDlg.folder, bookEditorDlg.index))
                bookEditorDlg.loadPage(bookEditorDlg.index)
        }
    }
    Dialog {
        id: bookReplaceDlg
        property var preview: ({})
        property string requestSignature: ""
        title: tx("book.replace_all")
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.NoButton
        function settings() {
            return {first:replaceFirst.value,last:replaceLast.value,caseSensitive:replaceCase.checked,
                wholeWord:replaceWhole.checked,skipReviewed:replaceReviewed.checked,keepLayout:replaceLayout.checked}
        }
        function signature() {
            return JSON.stringify([bookEditorDlg.folder,bookFindAll.text,bookReplaceAllText.text,settings()])
        }
        onOpened: {
            replaceFirst.value=1
            replaceLast.value=Math.max(1,bookEditorDlg.total)
            preview=({})
            requestSignature=""
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.replace_warning"); wrapMode: Text.WordWrap; Layout.preferredWidth: 420 }
            TextField { id: bookFindAll; placeholderText: tx("book.find"); maximumLength: 1000; Layout.fillWidth: true }
            TextField { id: bookReplaceAllText; placeholderText: tx("book.replace_with"); maximumLength: 1000; Layout.fillWidth: true }
            RowLayout {
                Label { text: tx("book.first_page") }
                SpinBox { id: replaceFirst; from: 1; to: Math.max(1,bookEditorDlg.total); editable: true }
                Label { text: tx("book.last_page") }
                SpinBox { id: replaceLast; from: 1; to: Math.max(1,bookEditorDlg.total); editable: true }
            }
            CheckBox { id: replaceCase; text: tx("book.search_case"); checked: true }
            CheckBox { id: replaceWhole; text: tx("book.whole_word") }
            CheckBox { id: replaceReviewed; text: tx("book.skip_reviewed"); checked: true }
            CheckBox { id: replaceLayout; text: tx("book.keep_layout_replace"); checked: true }
            Label {
                visible: !!bookReplaceDlg.preview.token && bookReplaceDlg.requestSignature===bookReplaceDlg.signature()
                text: visible ? tx("book.replace_preview_result",[bookReplaceDlg.preview.occurrences,bookReplaceDlg.preview.pages,
                    bookReplaceDlg.preview.protectedPages,bookReplaceDlg.preview.layoutRisk,bookReplaceDlg.preview.unprocessed]) : ""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.replace_preview")
                enabled: !pdfTools.busy && bookFindAll.text.length>0 && replaceFirst.value<=replaceLast.value
                onClicked: {
                    if (!bookEditorDlg.savePage()) return
                    bookReplaceDlg.preview=({})
                    bookReplaceDlg.requestSignature=bookReplaceDlg.signature()
                    pdfTools.startBookReplacementPreview(bookEditorDlg.folder,bookFindAll.text,bookReplaceAllText.text,bookReplaceDlg.settings())
                }
            }
            Button {
                text: tx("book.replace_all")
                enabled: !pdfTools.busy && !!bookReplaceDlg.preview.token && bookReplaceDlg.preview.occurrences>0 &&
                    bookReplaceDlg.requestSignature===bookReplaceDlg.signature()
                onClicked: {
                    if (!bookEditorDlg.savePage()) return
                    var opts=bookReplaceDlg.settings()
                    opts.previewToken=bookReplaceDlg.preview.token
                    if (pdfTools.startBookReplaceAll(bookEditorDlg.folder,bookFindAll.text,bookReplaceAllText.text,opts)) {
                        bookReplaceDlg.close()
                        bookEditorDlg.close()
                    }
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookReplaceDlg.close() }
        }
    }
    Dialog {
        id: bookLayoutDlg
        property var advancedStyle: ({})
        property var inlineRuns: []
        property string inlineText: ""
        property var tableOptions: ({})
        property var regions: []
        property int selectedRegion: -1
        property bool changing: false
        title: tx("book.layout_review")
        anchors.centerIn: parent
        width: Math.min(win.width - 60, 750)
        height: Math.min(win.height - 60, 590)
        modal: true
        closePolicy: Popup.NoAutoClose
        standardButtons: Dialog.NoButton
        function saveRegion() {
            if (selectedRegion < 0 || selectedRegion >= regions.length) return
            var region = regions[selectedRegion]
            if (region.type !== "table") {
                region.type = kindBox.currentValue
                if (region.type === "heading") region.headingLevel = regionHeadingLevel.value
                else delete region.headingLevel
                region.text = regionText.text
                if (inlineRuns.length) region.inlineRuns = JSON.parse(JSON.stringify(inlineRuns))
                else delete region.inlineRuns
                if (regionMarginRole.currentIndex===0) delete region.marginRole
                else region.marginRole=["","header","footer","number","footnote"][regionMarginRole.currentIndex]
                region.style = {
                    family: regionFont.text.trim(),
                    size: regionSize.value,
                    color: regionColor.currentValue,
                    alignment: regionAlign.currentValue,
                    bold: regionBold.checked,
                    italic: regionItalic.checked,
                    underline: regionUnderline.checked,
                    linePercent: regionLineSpacing.value,
                    afterPt: regionAfterSpacing.value
                }
                var advancedKeys = ["direction","beforePt","leftPt","rightPt","firstPt","strike",
                                    "highlight","keepLines","pageBreakBefore","letterSpacingPt"]
                for (var k = 0; k < advancedKeys.length; ++k) {
                    var key = advancedKeys[k]
                    if (advancedStyle[key] !== undefined) region.style[key] = advancedStyle[key]
                }
            } else {
                var rows = regionText.text.split("\n")
                var cells = []
                for (var r = 0; r < rows.length; ++r) cells.push(rows[r].split("\t"))
                region.rows = cells
                delete region.inlineRuns
                region.tableStyle = JSON.parse(JSON.stringify(tableOptions))
            }
            regions[selectedRegion] = region
        }
        function loadRegion(index) {
            saveRegion()
            selectedRegion = index
            if (index < 0 || index >= regions.length) return
            changing = true
            var region = regions[index]
            inlineRuns = []
            inlineFeedback.text=tx("book.inline_note")
            if (region.type === "table") {
                var lines = []
                for (var r = 0; r < region.rows.length; ++r) lines.push(region.rows[r].join("\t"))
                regionText.text = lines.join("\n")
                kindBox.currentIndex = 3
                tableOptions = JSON.parse(JSON.stringify(region.tableStyle || {}))
            } else {
                kindBox.currentIndex = region.type === "heading" ? 1 : region.type === "list" ? 2 : 0
                regionText.text = region.text
                inlineRuns = JSON.parse(JSON.stringify(region.inlineRuns || []))
                regionMarginRole.currentIndex=Math.max(0,["","header","footer","number","footnote"].indexOf(region.marginRole || ""))
                regionHeadingLevel.value = region.headingLevel || 2
                var style = region.style || {}
                advancedStyle = JSON.parse(JSON.stringify(style))
                regionFont.text = style.family || ""
                regionSize.value = style.size || (region.type === "heading" ? 15 : 11)
                regionBold.checked = style.bold === undefined ? region.type === "heading" : style.bold
                regionItalic.checked = !!style.italic
                regionUnderline.checked = !!style.underline
                regionLineSpacing.value = style.linePercent === undefined ? 100 : style.linePercent
                regionAfterSpacing.value = style.afterPt === undefined ? 0 : style.afterPt
                regionColor.currentIndex = Math.max(0, regionColor.indexOfValue(style.color || "#000000"))
                regionAlign.currentIndex = Math.max(0, regionAlign.indexOfValue(style.alignment || "auto"))
            }
            inlineText=regionText.text
            changing = false
        }
        function applyInline(key) {
            var a=Math.min(regionText.selectionStart,regionText.selectionEnd)
            var b=Math.max(regionText.selectionStart,regionText.selectionEnd)
            if (a===b || regionText.text.substring(a,b).indexOf("\n")>=0) return
            var rows=JSON.parse(JSON.stringify(inlineRuns))
            for (var i=0;i<rows.length;++i) {
                var end=rows[i].start+rows[i].length
                if (a===rows[i].start && b===end) {
                    if (rows[i][key]) delete rows[i][key]
                    else rows[i][key]=true
                    if (!rows[i].bold && !rows[i].italic && !rows[i].underline && !rows[i].strike) rows.splice(i,1)
                    inlineRuns=rows
                    inlineFeedback.text=""
                    return
                }
                if (a<end && b>rows[i].start) { inlineFeedback.text=tx("book.inline_overlap"); return }
            }
            if (rows.length>=256) return
            var run={start:a,length:b-a}
            run[key]=true
            rows.push(run)
            rows.sort(function(x,y){return x.start-y.start})
            inlineRuns=rows
            inlineFeedback.text=""
        }
        function tableCells() {
            var rows=regionText.text.split("\n").map(function(line) { return line.split("\t") })
            if (!rows.length || !rows[0].length) return []
            for (var r=0;r<rows.length;++r) if (rows[r].length!==rows[0].length) return []
            return rows
        }
        function resizeTable(axis, delta) {
            var cells=tableCells()
            if (!cells.length) return
            if (axis==="row") {
                if (delta>0 && cells.length<40) cells.push(Array(cells[0].length).fill(""))
                else if (delta<0 && cells.length>1 && cells[cells.length-1].every(function(s){return s===""})) cells.pop()
                else return
            } else {
                if (delta>0 && cells[0].length<24) cells.forEach(function(r){r.push("")})
                else if (delta<0 && cells[0].length>1 && cells.every(function(r){return r[r.length-1]===""})) cells.forEach(function(r){r.pop()})
                else return
            }
            regionText.text=cells.map(function(r){return r.join("\t")}).join("\n")
        }
        function changeRegions(rows, index) {
            selectedRegion = -1
            regions = rows
            regionPicker.currentIndex = index
            if (index >= 0) loadRegion(index)
            else regionText.text = ""
        }
        function proposeColumns(rightFirst) {
            saveRegion()
            var result=pdfTools.proposeBookColumns(regions,rightFirst)
            if (!result.length) { columnFeedback.text=tx("book.columns_unavailable"); return }
            columnFeedback.text=tx("book.columns_proposed")
            changeRegions(result,0)
        }
        function moveRegion(delta) {
            var next = selectedRegion + delta
            if (selectedRegion < 0 || next < 0 || next >= regions.length) return
            saveRegion()
            var rows = regions.slice()
            var item = rows.splice(selectedRegion, 1)[0]
            rows.splice(next, 0, item)
            changeRegions(rows, next)
        }
        function insertRegion(table) {
            if (regions.length >= 20000) return
            saveRegion()
            var rows = regions.slice()
            var next = selectedRegion < 0 ? rows.length : selectedRegion + 1
            rows.splice(next, 0, table ? {type: "table", rows: [["", ""], ["", ""]]} :
                {type: "paragraph", text: ""})
            changeRegions(rows, next)
        }
        function removeRegion() {
            if (selectedRegion < 0 || regions.length <= 1) return
            saveRegion()
            var rows = regions.slice()
            rows.splice(selectedRegion, 1)
            changeRegions(rows, Math.min(selectedRegion, rows.length - 1))
        }
        function begin(data,initialIndex) {
            columnFeedback.text = ""
            selectedRegion = -1
            regions = JSON.parse(JSON.stringify(data))
            regionPicker.currentIndex = regions.length ? Math.max(0,Math.min(regions.length-1,initialIndex || 0)) : -1
            loadRegion(regionPicker.currentIndex)
            open()
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.layout_warning"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ComboBox {
                id: regionPicker
                Layout.fillWidth: true
                model: bookLayoutDlg.regions.length
                delegate: ItemDelegate {
                    required property int index
                    width: regionPicker.width
                    text: tx("book.region", [index + 1])
                }
                displayText: currentIndex >= 0 ? tx("book.region", [currentIndex + 1]) : ""
                onActivated: function(index) { bookLayoutDlg.loadRegion(index) }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Button { text: tx("book.add_paragraph"); enabled: bookLayoutDlg.regions.length < 20000; onClicked: bookLayoutDlg.insertRegion(false) }
                Button { text: tx("book.add_table"); enabled: bookLayoutDlg.regions.length < 20000; onClicked: bookLayoutDlg.insertRegion(true) }
                Button { text: tx("book.move_up"); enabled: bookLayoutDlg.selectedRegion > 0; onClicked: bookLayoutDlg.moveRegion(-1) }
                Button { text: tx("book.move_down"); enabled: bookLayoutDlg.selectedRegion >= 0 && bookLayoutDlg.selectedRegion + 1 < bookLayoutDlg.regions.length; onClicked: bookLayoutDlg.moveRegion(1) }
                Button { text: tx("book.remove_region"); enabled: bookLayoutDlg.regions.length > 1 && bookLayoutDlg.selectedRegion >= 0; onClicked: bookLayoutDlg.removeRegion() }
                Button { text: tx("book.columns_ltr"); enabled: bookLayoutDlg.regions.length>=4; onClicked: bookLayoutDlg.proposeColumns(false) }
                Button { text: tx("book.columns_rtl"); enabled: bookLayoutDlg.regions.length>=4; onClicked: bookLayoutDlg.proposeColumns(true) }
            }
            Label { id: columnFeedback; text: ""; visible: text.length>0; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ComboBox {
                id: kindBox
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "code"
                model: [
                    {label: tx("book.paragraph"), code: "paragraph"},
                    {label: tx("book.heading"), code: "heading"},
                    {label: tx("book.list"), code: "list"},
                    {label: tx("book.table"), code: "table"}
                ]
                enabled: currentIndex !== 3 && bookLayoutDlg.selectedRegion >= 0
                delegate: ItemDelegate {
                    required property var modelData
                    width: kindBox.width
                    text: modelData.label
                    enabled: modelData.code !== "table"
                }
            }
            ComboBox {
                id: regionMarginRole
                visible: kindBox.currentIndex!==3
                enabled: bookLayoutDlg.selectedRegion>=0
                model: [tx("book.margin_body"),tx("book.margin_header"),tx("book.margin_footer"),tx("book.margin_number"),tx("book.margin_footnote")]
                Layout.fillWidth: true
            }
            RowLayout {
                visible: kindBox.currentIndex === 1
                Label { text: tx("book.heading_level") }
                SpinBox { id: regionHeadingLevel; from: 1; to: 6; value: 2 }
            }
            RowLayout {
                visible: kindBox.currentIndex !== 3
                Layout.fillWidth: true
                TextField {
                    id: regionFont
                    placeholderText: tx("book.style_font")
                    maximumLength: 80
                    Layout.fillWidth: true
                }
                SpinBox { id: regionSize; from: 8; to: 48; value: 11; editable: true }
                CheckBox { id: regionBold; text: tx("book.style_bold") }
                CheckBox { id: regionItalic; text: tx("book.style_italic") }
                CheckBox { id: regionUnderline; text: tx("book.style_underline") }
            }
            RowLayout {
                visible: kindBox.currentIndex !== 3
                Layout.fillWidth: true
                ComboBox {
                    id: regionColor
                    textRole: "label"
                    valueRole: "code"
                    model: [
                        {label: tx("book.style_black"), code: "#000000"},
                        {label: tx("book.style_blue"), code: "#174EA6"},
                        {label: tx("book.style_red"), code: "#9C2626"},
                        {label: tx("book.style_green"), code: "#176B3A"}
                    ]
                }
                ComboBox {
                    id: regionAlign
                    textRole: "label"
                    valueRole: "code"
                    model: [
                        {label: tx("book.style_auto"), code: "auto"},
                        {label: tx("book.style_left"), code: "left"},
                        {label: tx("book.style_center"), code: "center"},
                        {label: tx("book.style_right"), code: "right"},
                        {label: tx("book.style_justify"), code: "justify"}
                    ]
                }
                Label { text: tx("book.style_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            }
            RowLayout {
                visible: kindBox.currentIndex !== 3
                Label { text: tx("book.line_spacing") }
                SpinBox { id: regionLineSpacing; from: 100; to: 200; stepSize: 10; value: 100; editable: true }
                Label { text: tx("book.after_spacing") }
                SpinBox { id: regionAfterSpacing; from: 0; to: 36; value: 0; editable: true }
            }
            Button {
                text: tx("book.advanced_style")
                visible: kindBox.currentIndex !== 3
                enabled: bookLayoutDlg.selectedRegion >= 0
                onClicked: bookAdvancedStyleDlg.open()
            }
            Label { text: tx("book.table_hint"); visible: kindBox.currentIndex === 3; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Flow {
                Layout.fillWidth: true
                visible: kindBox.currentIndex===3
                spacing: 5
                Button { text: tx("book.table_add_row"); onClicked: bookLayoutDlg.resizeTable("row",1) }
                Button { text: tx("book.table_add_column"); onClicked: bookLayoutDlg.resizeTable("column",1) }
                Button { text: tx("book.table_remove_row"); onClicked: bookLayoutDlg.resizeTable("row",-1) }
                Button { text: tx("book.table_remove_column"); onClicked: bookLayoutDlg.resizeTable("column",-1) }
                Button { text: tx("book.table_options"); onClicked: bookTableOptionsDlg.open() }
            }
            Label {
                visible: kindBox.currentIndex===3
                text: tx("book.table_resize_note")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Flow {
                Layout.fillWidth: true
                visible: kindBox.currentIndex!==3
                spacing: 4
                Button { text: tx("book.inline_bold"); enabled: regionText.selectionStart!==regionText.selectionEnd; onClicked: bookLayoutDlg.applyInline("bold") }
                Button { text: tx("book.inline_italic"); enabled: regionText.selectionStart!==regionText.selectionEnd; onClicked: bookLayoutDlg.applyInline("italic") }
                Button { text: tx("book.inline_underline"); enabled: regionText.selectionStart!==regionText.selectionEnd; onClicked: bookLayoutDlg.applyInline("underline") }
                Button { text: tx("book.inline_strike"); enabled: regionText.selectionStart!==regionText.selectionEnd; onClicked: bookLayoutDlg.applyInline("strike") }
                Button { text: tx("book.inline_clear"); enabled: bookLayoutDlg.inlineRuns.length>0; onClicked: { bookLayoutDlg.inlineRuns=[]; inlineFeedback.text="" } }
                Label { text: tx("book.inline_count",[bookLayoutDlg.inlineRuns.length]) }
            }
            Label { id: inlineFeedback; visible: kindBox.currentIndex!==3; text: tx("book.inline_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    id: regionText; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                    onTextChanged: {
                        if (!bookLayoutDlg.changing) {
                            var oldCount=bookLayoutDlg.inlineRuns.length
                            if (oldCount) {
                                bookLayoutDlg.inlineRuns=pdfTools.remapBookInline(bookLayoutDlg.inlineText,text,bookLayoutDlg.inlineRuns)
                                if (bookLayoutDlg.inlineRuns.length<oldCount) inlineFeedback.text=tx("book.inline_reset")
                            }
                            bookLayoutDlg.inlineText=text
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.apply_layout")
                enabled: bookLayoutDlg.regions.length > 0
                onClicked: {
                    bookLayoutDlg.saveRegion()
                    if (pdfTools.saveBookLayout(bookEditorDlg.folder, bookEditorDlg.index, bookLayoutDlg.regions)) {
                        bookEditorDlg.loadPage(bookEditorDlg.index)
                        bookLayoutDlg.close()
                    }
                }
            }
            Button { text: tx("dialog.cancel"); onClicked: bookLayoutDlg.close() }
        }
    }
    Dialog {
        id: bookTableOptionsDlg
        title: tx("book.table_options")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width-40,540)
        height: Math.min(win.height-40,620)
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            var s=bookLayoutDlg.tableOptions
            tableHeader.checked=!!s.header
            tableBorders.checked=s.borders===undefined || s.borders
            tableDirection.currentIndex=s.direction==="rtl"?1:0
            tableAlignment.currentIndex=s.alignment==="right"?2:s.alignment==="center"?1:0
            tablePadding.value=s.padding===undefined?3:s.padding
            tableWidthPct.value=s.widthPercent || 100
            tableFontPt.value=s.fontSize || 11
            tableBorderPt.value=s.borderEighthPt || 4
            tableCellAlign.currentIndex=Math.max(0,["auto","left","center","right"].indexOf(s.cellAlignment || "auto"))
            tableVertical.currentIndex=Math.max(0,["top","center","bottom"].indexOf(s.verticalAlignment || "top"))
            tableHeaderFill.text=s.headerFill || ""
            tableBodyFill.text=s.bodyFill || ""
            tableAlternateFill.text=s.alternateFill || ""
            tableTextColor.text=s.textColor || ""
            tableBorderColor.text=s.borderColor || ""
        }
        onAccepted: {
            var next={header:tableHeader.checked,borders:tableBorders.checked,
                direction:tableDirection.currentIndex===1?"rtl":"ltr",
                alignment:["left","center","right"][tableAlignment.currentIndex],
                padding:tablePadding.value,widthPercent:tableWidthPct.value,fontSize:tableFontPt.value,
                borderEighthPt:tableBorderPt.value,cellAlignment:["auto","left","center","right"][tableCellAlign.currentIndex],
                verticalAlignment:["top","center","bottom"][tableVertical.currentIndex]}
            var colors={headerFill:tableHeaderFill.text.trim(),bodyFill:tableBodyFill.text.trim(),
                alternateFill:tableAlternateFill.text.trim(),textColor:tableTextColor.text.trim(),borderColor:tableBorderColor.text.trim()}
            for (var key in colors) {
                if (colors[key] && !/^#[0-9a-fA-F]{6}$/.test(colors[key])) {
                    showToast("book.table_color_invalid",[])
                    return
                }
                if (colors[key]) next[key]=colors[key]
            }
            bookLayoutDlg.tableOptions=next
        }
        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
            CheckBox { id:tableHeader; text:tx("book.table_header") }
            CheckBox { id:tableBorders; text:tx("book.table_borders") }
            Label { text:tx("book.style_direction") }
            ComboBox { id:tableDirection; model:[tx("book.style_ltr"),tx("book.style_rtl")]; Layout.fillWidth:true }
            Label { text:tx("book.table_alignment") }
            ComboBox { id:tableAlignment; model:[tx("book.style_left"),tx("book.style_center"),tx("book.style_right")]; Layout.fillWidth:true }
            RowLayout {
                Label { text:tx("book.table_padding") }
                SpinBox { id:tablePadding; from:0; to:12; editable:true }
            }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Label { text:tx("book.table_width_percent") }
                SpinBox { id:tableWidthPct; from:25; to:100; editable:true }
                Label { text:tx("book.table_font_pt") }
                SpinBox { id:tableFontPt; from:8; to:24; editable:true }
                Label { text:tx("book.table_border_eighth") }
                SpinBox { id:tableBorderPt; from:2; to:16; editable:true }
                Label { text:tx("book.table_cell_align") }
                ComboBox { id:tableCellAlign; model:[tx("book.style_auto"),tx("book.style_left"),tx("book.style_center"),tx("book.style_right")]; Layout.fillWidth:true }
                Label { text:tx("book.table_vertical") }
                ComboBox { id:tableVertical; model:[tx("book.table_top"),tx("book.style_center"),tx("book.table_bottom")]; Layout.fillWidth:true }
                Label { text:tx("book.table_header_fill") }
                TextField { id:tableHeaderFill; placeholderText:tx("book.table_hex_hint"); maximumLength:7; Layout.fillWidth:true }
                Label { text:tx("book.table_body_fill") }
                TextField { id:tableBodyFill; placeholderText:tx("book.table_hex_hint"); maximumLength:7; Layout.fillWidth:true }
                Label { text:tx("book.table_alternate_fill") }
                TextField { id:tableAlternateFill; placeholderText:tx("book.table_hex_hint"); maximumLength:7; Layout.fillWidth:true }
                Label { text:tx("book.table_text_color") }
                TextField { id:tableTextColor; placeholderText:tx("book.table_hex_hint"); maximumLength:7; Layout.fillWidth:true }
                Label { text:tx("book.table_border_color") }
                TextField { id:tableBorderColor; placeholderText:tx("book.table_hex_hint"); maximumLength:7; Layout.fillWidth:true }
            }
            Label { text:tx("book.table_color_note"); wrapMode:Text.WordWrap; Layout.fillWidth:true }
            }
        }
    }
    Dialog {
        id: bookAdvancedStyleDlg
        title: tx("book.advanced_style")
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 40, 540)
        height: Math.min(win.height - 40, 560)
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            var s = bookLayoutDlg.advancedStyle
            advancedDirection.currentIndex = Math.max(0,advancedDirection.indexOfValue(s.direction || "auto"))
            advancedBefore.value = s.beforePt || 0
            advancedLeft.value = s.leftPt || 0
            advancedRight.value = s.rightPt || 0
            advancedFirst.value = s.firstPt || 0
            advancedLetter.value = s.letterSpacingPt || 0
            advancedStrike.checked = !!s.strike
            advancedHighlight.currentIndex = Math.max(0,advancedHighlight.indexOfValue(s.highlight || "none"))
            advancedKeep.checked = !!s.keepLines
            advancedBreak.checked = !!s.pageBreakBefore
        }
        onAccepted: bookLayoutDlg.advancedStyle = {
            direction: advancedDirection.currentValue, beforePt: advancedBefore.value,
            leftPt: advancedLeft.value, rightPt: advancedRight.value, firstPt: advancedFirst.value,
            strike: advancedStrike.checked, highlight: advancedHighlight.currentValue,
            keepLines: advancedKeep.checked, pageBreakBefore: advancedBreak.checked,
            letterSpacingPt: advancedLetter.value
        }
        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                Label { text: tx("book.style_direction") }
                ComboBox {
                    id: advancedDirection
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "code"
                    model: [{label:tx("book.style_auto"),code:"auto"},
                            {label:tx("book.style_rtl"),code:"rtl"},
                            {label:tx("book.style_ltr"),code:"ltr"}]
                }
                GridLayout {
                    columns: 2
                    Layout.fillWidth: true
                    Label { text: tx("book.style_before") }
                    SpinBox { id: advancedBefore; from: 0; to: 36; editable: true }
                    Label { text: tx("book.style_left_indent") }
                    SpinBox { id: advancedLeft; from: 0; to: 72; editable: true }
                    Label { text: tx("book.style_right_indent") }
                    SpinBox { id: advancedRight; from: 0; to: 72; editable: true }
                    Label { text: tx("book.style_first_indent") }
                    SpinBox { id: advancedFirst; from: -36; to: 72; editable: true }
                    Label { text: tx("book.style_letter_spacing") }
                    SpinBox { id: advancedLetter; from: 0; to: 5; editable: true }
                }
                CheckBox { id: advancedStrike; text: tx("book.style_strike") }
                Label { text: tx("book.style_highlight") }
                ComboBox {
                    id: advancedHighlight
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "code"
                    model: [{label:tx("book.style_no_highlight"),code:"none"},
                            {label:tx("book.style_yellow_highlight"),code:"#FFF59D"},
                            {label:tx("book.style_blue_highlight"),code:"#BBDEFB"},
                            {label:tx("book.style_green_highlight"),code:"#C8E6C9"}]
                }
                CheckBox { id: advancedKeep; text: tx("book.style_keep_lines") }
                CheckBox { id: advancedBreak; text: tx("book.style_break_before") }
                Label { text: tx("book.style_advanced_note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            }
        }
    }
    Dialog {
        id: bookEditorDlg
        property string folder: ""
        property int total: 0
        property int index: 0
        property var pageData: ({})
        property bool loading: false
        property bool dirty: false
        property var suggestions: []
        title: tx("book.editor")
        anchors.centerIn: parent
        width: Math.min(win.width - 40, 1180)
        height: Math.min(win.height - 40, 780)
        modal: true
        closePolicy: Popup.NoAutoClose
        standardButtons: Dialog.NoButton
        Timer { id: bookAutosave; interval: 2200; repeat: false; onTriggered: { if (!pdfTools.busy) bookEditorDlg.savePage() } }
        function savePage() {
            if (!dirty) return true
            if (!pdfTools.saveBookPage(folder, index, bookText.text)) return false
            pageData=pdfTools.bookPage(folder,index)
            dirty = false
            return true
        }
        function loadPage(page) {
            if (!savePage()) return
            loading = true
            index = page
            pageData = pdfTools.bookPage(folder, page)
            bookText.text = pageData.text !== undefined ? pageData.text : ""
            dirty = false
            suggestions = []
            loading = false
        }
        function exportAs(format) {
            if (!savePage()) return
            bookExportOptions.begin(format)
        }
        ColumnLayout {
            anchors.fill: parent
            Label { text: tx("book.note"); wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text:tx("book.lang_embedded_note"); visible:bookEditorDlg.pageData.textSource==="embedded"; wrapMode:Text.WordWrap; Layout.fillWidth:true }
            Label { text: tx("book.auto_crop_review"); visible: !!bookEditorDlg.pageData.autoCropApplied && !bookEditorDlg.pageData.reviewed; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.orientation_review"); visible: !!bookEditorDlg.pageData.orientationReview && !bookEditorDlg.pageData.reviewed; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("book.bow_review"); visible: !!bookEditorDlg.pageData.bowReview && !bookEditorDlg.pageData.reviewed; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label {
                visible: !!bookEditorDlg.pageData.qualityReview && !bookEditorDlg.pageData.reviewed
                text: tx("book.quality_flag")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookEditorDlg.pageData.scanQuality && bookEditorDlg.pageData.scanQuality.contrast !== undefined
                text: visible ? tx("book.quality_metrics",[bookEditorDlg.pageData.scanQuality.contrast,
                    bookEditorDlg.pageData.scanQuality.darkPercent,bookEditorDlg.pageData.scanQuality.whitePercent,
                    bookEditorDlg.pageData.scanQuality.edgeDarkPercent]) : ""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookEditorDlg.pageData.scanQuality && bookEditorDlg.pageData.scanQuality.illuminationSpread !== undefined
                text: visible ? tx("book.illumination_metric",[bookEditorDlg.pageData.scanQuality.illuminationSpread]) : ""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookEditorDlg.pageData.processedQuality && bookEditorDlg.pageData.processedQuality.contrast !== undefined
                text: visible ? tx("book.processed_metrics",[bookEditorDlg.pageData.processedQuality.contrast,
                    bookEditorDlg.pageData.processedQuality.darkPercent,bookEditorDlg.pageData.processedQuality.whitePercent,
                    bookEditorDlg.pageData.processedQuality.edgeDarkPercent,bookEditorDlg.pageData.processedQuality.illuminationSpread]) : ""
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                property var quality:bookEditorDlg.pageData.scanQuality || ({})
                visible:quality.sparseContrast!==undefined && quality.edgeStrength!==undefined
                text:visible?tx("book.scan_detail_metrics",[quality.sparseContrast,quality.edgeStrength/100]):""
                wrapMode:Text.WordWrap
                Layout.fillWidth:true
            }
            Label {
                visible: bookEditorDlg.pageData.meanConfidence !== undefined
                text: tx("book.ocr_stats", [Math.round(bookEditorDlg.pageData.meanConfidence || 0),
                    bookEditorDlg.pageData.ocrWordCount || 0, bookEditorDlg.pageData.arabicWordCount || 0,
                    bookEditorDlg.pageData.latinWordCount || 0])
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: !!bookEditorDlg.pageData.autoLanguage
                text: tx(bookEditorDlg.pageData.ocrLanguage === "ara+eng" ? "book.lang_priority_ar" : "book.lang_priority_en")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: bookEditorDlg.pageData.scriptEvidence !== undefined
                text: tx("book.script_detected", [tx(bookEditorDlg.pageData.scriptEvidence === "arabic" ? "book.script_arabic" :
                    bookEditorDlg.pageData.scriptEvidence === "latin" ? "book.script_latin" :
                    bookEditorDlg.pageData.scriptEvidence === "mixed" ? "book.script_mixed" : "book.script_unknown")])
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                text: tx("book.review_inferred_table")
                visible: !bookEditorDlg.pageData.reviewed && (bookEditorDlg.pageData.layout || []).some(function(r) { return r.inferred === true })
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            RowLayout {
                Button { text: tx("book.previous"); enabled: bookEditorDlg.index > 0; onClicked: bookEditorDlg.loadPage(bookEditorDlg.index - 1) }
                SpinBox {
                    from: 1
                    to: Math.max(1, bookEditorDlg.total)
                    value: bookEditorDlg.index + 1
                    editable: true
                    onValueModified: bookEditorDlg.loadPage(value - 1)
                }
                Label { text: tx("book.progress", [bookEditorDlg.index + 1, bookEditorDlg.total]) }
                Button { text: tx("book.next"); enabled: bookEditorDlg.index + 1 < bookEditorDlg.total; onClicked: bookEditorDlg.loadPage(bookEditorDlg.index + 1) }
                Label { text: tx("book.low", [bookEditorDlg.pageData.lowConfidence || 0]) }
                Button {
                    text: tx("book.audit")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) pdfTools.startBookAudit(bookEditorDlg.folder) }
                }
                Button {
                    text: tx("book.backup")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) bookBackupDestinationDlg.open() }
                }
                Button {
                    text: tx("book.review_queue")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) pdfTools.startBookReviewQueue(bookEditorDlg.folder) }
                }
                Button {
                    text: tx("book.page_overview")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) bookOverviewDlg.begin() }
                }
                Button {
                    text: tx("book.margin_candidates")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) bookMarginsDlg.begin() }
                }
                Button {
                    text: tx("book.page_memo")
                    enabled: !pdfTools.busy
                    onClicked: { if (bookEditorDlg.savePage()) bookMemoDlg.begin(bookEditorDlg.index) }
                }
                Button {
                    text: bookEditorDlg.pageData.reviewed ? tx("book.review_reopen") : tx("book.review_mark")
                    enabled: !pdfTools.busy && bookEditorDlg.pageData.text !== undefined
                    onClicked: {
                        if (!bookEditorDlg.savePage()) return
                        if (pdfTools.markBookReviewed(bookEditorDlg.folder, bookEditorDlg.index, !bookEditorDlg.pageData.reviewed))
                            bookEditorDlg.loadPage(bookEditorDlg.index)
                    }
                }
                CheckBox { id: showCleanBook; text: tx("book.cleaned_preview"); visible: !!bookEditorDlg.pageData.cleanPreview; checked: false }
                CheckBox {
                    id: showOcrBoxes
                    text: tx("book.ocr_boxes")
                    enabled: !!bookEditorDlg.pageData.ocrWidth && (!bookEditorDlg.pageData.cleanPreview || showCleanBook.checked)
                    checked: false
                }
                Item { Layout.fillWidth: true }
                Button { text: tx("book.save"); enabled: bookEditorDlg.dirty; onClicked: bookEditorDlg.savePage() }
                Button { text: tx("book.layout_review"); enabled: !bookEditorDlg.dirty && bookEditorDlg.pageData.text !== undefined; onClicked: {
                    var page = bookEditorDlg.pageData
                    var regions = page.layout || []
                    if (!page.layoutEdited && (page.text !== page.originalText || !page.layoutMatchesText))
                        regions = [{type: "paragraph", text: page.text}]
                    if (!regions.length) regions = [{type: "paragraph", text: page.text || ""}]
                    bookLayoutDlg.begin(regions)
                } }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: tx("book.review_word") }
                ComboBox {
                    id: uncertainWords
                    Layout.fillWidth: true
                    model: bookEditorDlg.pageData.uncertain || []
                    textRole: "word"
                    enabled: count > 0
                    onActivated: function(index) {
                        var word = model[index].word
                        bookEditorDlg.suggestions = pdfTools.bookSuggestions(bookEditorDlg.folder, bookEditorDlg.index, word)
                        var position = bookText.text.indexOf(word, bookText.cursorPosition)
                        if (position < 0) position = bookText.text.indexOf(word)
                        if (position >= 0) {
                            bookText.forceActiveFocus()
                            bookText.select(position, position + word.length)
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                ComboBox { id: suggestionBox; model: bookEditorDlg.suggestions; Layout.fillWidth: true; enabled: count > 0 }
                Button {
                    text: tx("book.apply_suggestion")
                    enabled: suggestionBox.count > 0 && uncertainWords.count > 0 && bookText.selectedText === uncertainWords.model[uncertainWords.currentIndex].word
                    onClicked: {
                        var start = bookText.selectionStart
                        var end = bookText.selectionEnd
                        bookText.remove(start, end)
                        bookText.insert(start, suggestionBox.currentText)
                    }
                }
                Button {
                    text: tx("book.dictionary_add")
                    enabled: bookText.selectedText.length > 0 && bookText.selectedText.length <= 64
                    onClicked: pdfTools.addBookDictionaryWord(bookEditorDlg.folder, bookText.selectedText)
                }
                Button {
                    text: tx("book.search_all")
                    enabled: !pdfTools.busy
                    onClicked: {
                        if (bookEditorDlg.savePage()) {
                            bookSearchDlg.searchResults = ({})
                            bookSearchDlg.open()
                        }
                    }
                }
                Button { text: tx("book.replace_all"); enabled: !pdfTools.busy; onClicked: bookReplaceDlg.open() }
                Button { text: tx("book.rerun"); enabled: !pdfTools.busy; onClicked: bookRerunDlg.open() }
                Button { text: tx("book.geometry"); enabled: !pdfTools.busy && !!bookEditorDlg.pageData.preview; onClicked: bookGeometryDlg.begin() }
                Button {
                    text: tx("book.figure_or_region")
                    enabled: !pdfTools.busy && !!bookEditorDlg.pageData.preview
                    onClicked: { if (bookEditorDlg.savePage()) bookFigureDlg.open() }
                }
                Button { text: tx("book.restore"); enabled: !pdfTools.busy && (!!bookEditorDlg.pageData.history && bookEditorDlg.pageData.history.length > 0 || bookEditorDlg.dirty); onClicked: bookRestoreDlg.open() }
                Button {
                    text: tx("book.redo")
                    enabled: !pdfTools.busy && !bookEditorDlg.dirty && !!bookEditorDlg.pageData.redo && bookEditorDlg.pageData.redo.length > 0
                    onClicked: {
                        if (pdfTools.redoBookRevision(bookEditorDlg.folder, bookEditorDlg.index))
                            bookEditorDlg.loadPage(bookEditorDlg.index)
                    }
                }
            }
            RowLayout {
                Layout.fillHeight: true
                Layout.fillWidth: true
                Image {
                    id: bookScanImage
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    source: showCleanBook.checked && bookEditorDlg.pageData.cleanPreview ? bookEditorDlg.pageData.cleanPreview : bookEditorDlg.pageData.preview || ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                    Canvas {
                        id: bookWordOverlay
                        anchors.fill: parent
                        visible: showOcrBoxes.checked && showOcrBoxes.enabled && bookScanImage.status===Image.Ready
                        property var pageRecord: bookEditorDlg.pageData
                        property real imageW: bookScanImage.paintedWidth
                        property real imageH: bookScanImage.paintedHeight
                        onPageRecordChanged: requestPaint()
                        onImageWChanged: requestPaint()
                        onImageHChanged: requestPaint()
                        onVisibleChanged: requestPaint()
                        onPaint: {
                            var ctx=getContext("2d")
                            ctx.clearRect(0,0,width,height)
                            if (!visible || !pageRecord.ocrWidth || !pageRecord.ocrHeight) return
                            var sx=imageW/pageRecord.ocrWidth, sy=imageH/pageRecord.ocrHeight
                            var dx=(width-imageW)/2, dy=(height-imageH)/2
                            var words=pageRecord.words || []
                            ctx.strokeStyle="#d97706"
                            ctx.lineWidth=1.5
                            var drawn=0
                            for (var i=0;i<words.length && drawn<2000;++i) {
                                var w=words[i]
                                if (w.confidence>=70 || w.width<=0 || w.height<=0 ||
                                    w.x<0 || w.y<0 || w.x+w.width>pageRecord.ocrWidth ||
                                    w.y+w.height>pageRecord.ocrHeight) continue
                                ctx.strokeRect(dx+w.x*sx,dy+w.y*sy,w.width*sx,w.height*sy)
                                ++drawn
                            }
                        }
                    }
                }
                ScrollView {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    TextArea {
                        id: bookText
                        readOnly: bookEditorDlg.pageData.text === undefined
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        placeholderText: tx("book.not_processed")
                        onTextChanged: {
                            if (!bookEditorDlg.loading && !readOnly) {
                                bookEditorDlg.dirty = true
                                bookAutosave.restart()
                            }
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("book.resume")
                onClicked: {
                    if (!bookEditorDlg.savePage()) return
                    if (pdfTools.resumeBook(bookEditorDlg.folder)) bookEditorDlg.close()
                }
            }
            Button {
                text: tx("book.append")
                enabled: !pdfTools.busy
                onClicked: {
                    if (bookEditorDlg.savePage() && requireProvider("qpdf") && (pdfTools.bookInfo(bookEditorDlg.folder).languages==="embedded" || requireProvider("tesseract")))
                        bookAppendDlg.open()
                }
            }
            Button {
                text: tx("book.append_images")
                enabled: !pdfTools.busy
                onClicked: {
                    if (bookEditorDlg.savePage() && requireProvider("qpdf") && (pdfTools.bookInfo(bookEditorDlg.folder).languages==="embedded" || requireProvider("tesseract")))
                        bookAppendPhotoMenu.open()
                }
                Menu {
                    id: bookAppendPhotoMenu
                    MenuItem { text: tx("book.append_images"); onTriggered: bookAppendImagesDlg.open() }
                    MenuItem { text: tx("book.append_folder"); onTriggered: bookAppendFolderDlg.open() }
                    MenuItem { text: tx("book.append_archive"); onTriggered: bookAppendArchiveDlg.open() }
                }
            }
            Button { text: tx("book.export_docx"); onClicked: bookEditorDlg.exportAs("docx") }
            Button { text: tx("book.export_pdf"); onClicked: bookEditorDlg.exportAs("pdf") }
            Button {
                text: tx("book.more_exports")
                onClicked: bookExtraExportMenu.open()
                Menu {
                    id: bookExtraExportMenu
                    MenuItem { text: tx("book.export_txt"); onTriggered: bookEditorDlg.exportAs("txt") }
                    MenuItem { text: tx("book.export_html"); onTriggered: bookEditorDlg.exportAs("html") }
                    MenuItem { text: tx("book.export_epub"); onTriggered: bookEditorDlg.exportAs("epub") }
                    MenuItem { text: tx("book.export_odt"); onTriggered: bookEditorDlg.exportAs("odt") }
                    MenuItem { text: tx("book.export_images"); onTriggered: bookEditorDlg.exportAs("zip") }
                }
            }
            Button { text: tx("book.structured_docx"); onClicked: bookEditorDlg.exportAs("structured-docx") }
            Button { text: tx("book.structured_pdf"); onClicked: bookEditorDlg.exportAs("structured-pdf") }
            Button { text: tx("dialog.close"); onClicked: { if (bookEditorDlg.savePage()) bookEditorDlg.close() } }
        }
    }

    Dialog {
        id: reportDlg
        title: tx("dialog.report_title")
        modal: true
        standardButtons: Dialog.NoButton
        ScrollView {
            width: 650
            height: 420
            TextArea { text: toolReport; readOnly: true; wrapMode: Text.WrapAnywhere }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: reportDlg.close() } }
    }

    Dialog {
        id: providersDlg
        title: tx("dialog.providers_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("provider.local_only"); font.bold: true }
            Label { text: tx("provider.security") + ": " + (providersState.qpdf ? tx("common.available") : tx("common.not_installed")) }
            Label { text: tx("provider.ocr") + ": " + (providersState.tesseract ? tx("common.available") : tx("common.not_installed")) }
            Label { text: tx("provider.office") + ": " + (providersState.libreOffice ? tx("common.available") : tx("common.not_installed")) }
            Label { text: tx("provider.optional_note"); color: mutedColor; wrapMode: Text.WordWrap; Layout.preferredWidth: 480 }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.refresh"); onClicked: pdfTools.refreshProviders() }
            Button { text: tx("dialog.close"); onClicked: providersDlg.close() }
        }
    }

    Dialog {
        id: privacyDlg
        title: tx("dialog.privacy_title")
        modal: true
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("privacy.heading"); font.pixelSize: 19; font.bold: true }
            Label { text: tx("privacy.body"); wrapMode: Text.WordWrap; Layout.preferredWidth: 500 }
            Label { text: tx("privacy.no_cloud"); font.bold: true; color: accentColor }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: privacyDlg.close() } }
    }

    Dialog {
        id: aboutDlg
        title: tx("dialog.about_title")
        standardButtons: Dialog.NoButton
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: "◈"; font.pixelSize: 52; color: accentColor; Layout.alignment: Qt.AlignHCenter }
            Label { text: tx("dialog.about_product"); font.pixelSize: 22; font.bold: true; Layout.alignment: Qt.AlignHCenter }
            Label { text: tx("dialog.about_body", [Qt.application.version]); horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; Layout.preferredWidth: 480 }
            Label { text: tx("dialog.about_license"); color: mutedColor; Layout.alignment: Qt.AlignHCenter }
            Button { text: tx("action.project_page"); Layout.alignment: Qt.AlignHCenter; onClicked: appSettings.openProjectPage() }
            Button { text: tx("action.support"); enabled: appSettings.supportAvailable; Layout.alignment: Qt.AlignHCenter; onClicked: appSettings.openSupportPage() }
            Label { visible: !appSettings.supportAvailable; text: tx("support.not_configured"); color: mutedColor; wrapMode: Text.WordWrap; Layout.preferredWidth: 440; horizontalAlignment: Text.AlignHCenter }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.ok"); onClicked: aboutDlg.close() } }
    }

    Dialog {
        id: preferencesDlg
        title: tx("dialog.preferences_title")
        modal: true
        standardButtons: Dialog.NoButton
        width: 520
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            CheckBox {
                text: tx("action.dark_mode")
                checked: appSettings.darkMode
                onToggled: appSettings.darkMode = checked
            }
            CheckBox {
                text: tx("action.adaptive_performance")
                checked: appSettings.adaptivePerformance
                onToggled: appSettings.adaptivePerformance = checked
            }
            Label {
                text: tx("preferences.performance_profile", [performanceProfileLabel(), i18n.number(appSettings.totalMemoryMB)])
                color: appSettings.performanceProfile === "eco" ? accentEmerald : appSettings.performanceProfile === "performance" ? accentViolet : accentColor
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            CheckBox {
                text: tx("action.low_memory")
                checked: appSettings.lowMemoryMode
                enabled: !appSettings.adaptivePerformance
                onToggled: appSettings.lowMemoryMode = checked
            }
            CheckBox {
                text: tx("action.single_key_shortcuts")
                checked: appSettings.singleKeyShortcuts
                onToggled: appSettings.singleKeyShortcuts = checked
            }
            Label {
                text: tx("preferences.shortcuts_note")
                color: mutedColor
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            CheckBox {
                text: tx("action.safe_graphics")
                checked: appSettings.safeGraphics
                onToggled: appSettings.safeGraphics = checked
            }
            Label {
                text: tx("preferences.safe_graphics_note")
                color: mutedColor
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                text: tx("preferences.schema", [i18n.number(appSettings.settingsSchemaVersion)])
                color: mutedColor
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            RowLayout {
                Button {
                    text: tx("home.clear_recent")
                    enabled: appSettings.recentFiles.length > 0
                    onClicked: appSettings.clearRecentFiles()
                }
                Button {
                    text: tx("action.reset_settings")
                    onClicked: {
                        appSettings.resetApplicationSettings(true)
                        showToast("info.settings_reset", [])
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.close"); onClicked: preferencesDlg.close() }
        }
    }

    Dialog {
        id: propertiesDlg
        title: tx("dialog.properties_title")
        modal: true
        standardButtons: Dialog.NoButton
        width: 600
        onOpened: documentProperties = pdfDocument ? pdfDocument.properties() : ({})
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            Label { text: tx("properties.name") + ": " + (documentProperties.title || ""); color: textColor; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: tx("properties.path") + ": " + (documentProperties.path || ""); color: mutedColor; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
            Label { text: tx("properties.pages") + ": " + i18n.number(documentProperties.pages || 0); color: textColor }
            Label { text: tx("properties.size") + ": " + i18n.number(documentProperties.sizeBytes || 0) + " " + tx("properties.bytes"); color: textColor }
            Label { text: tx("properties.format") + ": " + (documentProperties.format || ""); color: textColor }
        }
        footer: DialogButtonBox {
            Button { text: tx("dialog.close"); onClicked: propertiesDlg.close() }
        }
    }

    function openPrintOptions(currentPageOnly, preview) {
        printOptions.document = pdfDocument
        printOptions.previewFirst = preview
        printerChoice.model = printService.printers()
        printerChoice.currentIndex = printerChoice.count > 0 ? 0 : -1
        printFrom.value = currentPageOnly ? pdfDocument.currentPage + 1 : 1
        printTo.value = currentPageOnly ? printFrom.value : pdfDocument.pageCount
        printCopies.value = 1
        printOrientation.currentIndex = 0
        actualPrintSize.checked = true
        printScale.value = 100
        printBooklet.checked=false
        printBinding.currentIndex=0
        printSignature.currentIndex=0
        printSide.currentIndex=0
        printSubset.currentIndex=0
        printDuplex.currentIndex=0
        printReverse.checked=false
        printMono.checked=false
        printFit.checked=false
        printGutter.value=4
        printOptions.open()
    }

    Dialog {
        id: printOptions
        property var document: null
        property bool previewFirst: false
        title: tx("action.print")
        modal: true
        anchors.centerIn: parent
        width: Math.min(560, win.width - 32)
        height: Math.min(680,win.height-40)

        function jobSettings() {
            return {
                printer: printerChoice.currentValue || "",
                paper: printPaper.currentValue || "",
                from: printFrom.value,
                to: printTo.value,
                copies: printCopies.value,
                landscape: printOrientation.currentIndex === 1,
                scale: actualPrintSize.checked ? 100 : printScale.value,
                fit:printFit.checked,monochrome:printMono.checked,
                booklet:printBooklet.checked,rightBinding:printBooklet.checked && printBinding.currentIndex===1,
                signature:printBooklet.checked?[0,4,8,16,32][printSignature.currentIndex]:0,
                side:printBooklet.checked?["all","front","back"][printSide.currentIndex]:"all",
                subset:printBooklet.checked?"all":["all","odd","even"][printSubset.currentIndex],
                reverse:!printBooklet.checked && printReverse.checked,
                gutterMm:printBooklet.checked?printGutter.value:0,
                duplex:printDuplex.enabled && printDuplex.currentIndex>=0?printDuplex.currentValue:"none"
            }
        }
        property var planInfo: document ? printService.printPlanInfo(document.pageCount,jobSettings()) : ({})
        function submit(preview) {
            var settings=jobSettings()
            if (preview)
                printService.printPreview(document, settings)
            else if (printService.printDocument(document, settings))
                close()
        }

        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
            GridLayout {
            width: parent.width
            columns: 2
            columnSpacing: 16
            rowSpacing: 10
            Label { text: tx("print.printer") }
            ComboBox {
                id: printerChoice
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "name"
                displayText: count ? currentText : tx("print.error.no_printer")
                Accessible.name: tx("print.printer")
            }
            Label { text: tx("print.paper") }
            ComboBox {
                id: printPaper
                Layout.fillWidth: true
                model: printerChoice.currentValue ? printService.paperSizes(printerChoice.currentValue) : []
                textRole: "name"
                valueRole: "key"
                displayText: count ? currentText : tx("print.default_paper")
                Accessible.name: tx("print.paper")
                onModelChanged: currentIndex = count ? 0 : -1
            }
            Label { text: tx("print.orientation") }
            ComboBox {
                id: printOrientation
                Layout.fillWidth: true
                model: [tx("print.portrait"), tx("print.landscape")]
                enabled: !printBooklet.checked
                Accessible.name: tx("print.orientation")
            }
            Label { text: tx("print.pages") }
            RowLayout {
                Label { text: tx("print.from") }
                SpinBox {
                    id: printFrom
                    from: 1
                    to: printOptions.document ? Math.max(1, printOptions.document.pageCount) : 1
                    editable: true
                    Accessible.name: tx("print.from")
                }
                Label { text: tx("print.to") }
                SpinBox {
                    id: printTo
                    from: 1
                    to: printFrom.to
                    editable: true
                    Accessible.name: tx("print.to")
                }
            }
            Label { text: tx("print.copies") }
            SpinBox {
                id: printCopies
                from: 1
                to: 99
                editable: true
                Accessible.name: tx("print.copies")
            }
            Label { text: tx("print.scale_title"); Layout.alignment: Qt.AlignTop }
            ColumnLayout {
                RadioButton { id: actualPrintSize; text: tx("print.actual_size"); checked: true; enabled: !printBooklet.checked && !printFit.checked }
                RadioButton { id: customPrintSize; text: tx("print.custom_scale"); enabled: !printBooklet.checked && !printFit.checked }
                SpinBox {
                    id: printScale
                    enabled: customPrintSize.checked && !printFit.checked && !printBooklet.checked
                    from: 10
                    to: 400
                    value: 100
                    editable: true
                    Accessible.name: tx("print.custom_scale")
                }
            }
            CheckBox { id:printFit; text:tx("print.fit"); Layout.columnSpan:2; enabled:!printBooklet.checked }
            CheckBox { id:printMono; text:tx("print.grayscale"); Layout.columnSpan:2 }
            CheckBox {
                id:printBooklet
                text:tx("print.booklet")
                Layout.columnSpan:2
                onToggled: { printDuplex.currentIndex=0; printSide.currentIndex=0 }
            }
            Label { text:tx("print.binding"); visible:printBooklet.checked }
            ComboBox { id:printBinding; model:[tx("print.bind_left"),tx("print.bind_right")]; visible:printBooklet.checked; Layout.fillWidth:true }
            Label { text:tx("print.signature"); visible:printBooklet.checked }
            ComboBox { id:printSignature; model:[tx("print.signature_all"),"4","8","16","32"]; visible:printBooklet.checked; Layout.fillWidth:true }
            Label { text:tx("print.sides"); visible:printBooklet.checked }
            ComboBox {
                id:printSide
                model:[tx("print.all"),tx("print.front"),tx("print.back")]
                visible:printBooklet.checked
                Layout.fillWidth:true
                onActivated: printDuplex.currentIndex=0
            }
            Label { text:tx("print.gutter"); visible:printBooklet.checked }
            SpinBox { id:printGutter; from:0; to:20; value:4; editable:true; visible:printBooklet.checked }
            Label { text:tx("print.subset"); visible:!printBooklet.checked }
            ComboBox { id:printSubset; model:[tx("print.all"),tx("print.odd"),tx("print.even")]; visible:!printBooklet.checked; Layout.fillWidth:true }
            CheckBox { id:printReverse; text:tx("print.reverse"); visible:!printBooklet.checked; Layout.columnSpan:2 }
            Label { text:tx("print.duplex") }
            ComboBox {
                id:printDuplex
                Layout.fillWidth:true
                enabled: !printBooklet.checked || printSide.currentIndex===0
                textRole:"label"
                valueRole:"code"
                model: {
                    var modes=printService.duplexModes(printerChoice.currentValue || "")
                    var rows=[{label:tx("print.one_side"),code:"none"}]
                    if (!printBooklet.checked && modes.indexOf("long")>=0) rows.push({label:tx("print.duplex_long"),code:"long"})
                    if (modes.indexOf("short")>=0) rows.push({label:tx("print.duplex_short"),code:"short"})
                    return rows
                }
                onModelChanged: currentIndex=0
            }
            Label {
                Layout.columnSpan:2
                Layout.fillWidth:true
                text:printOptions.planInfo.sides!==undefined?tx("print.plan_counts",[printOptions.planInfo.sides,printOptions.planInfo.blankSlots]):tx("print.error.invalid_plan")
                wrapMode:Text.WordWrap
            }
            Label {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                text: printBooklet.checked?tx("print.booklet_hint"):printFit.checked?tx("print.fit_hint"):tx("print.scale_hint")
                wrapMode: Text.WordWrap
            }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: tx("action.print")
                highlighted: !printOptions.previewFirst
                enabled: printerChoice.currentIndex >= 0 && printOptions.planInfo.sides>0
                onClicked: printOptions.submit(false)
            }
            Button {
                text: tx("action.print_preview")
                highlighted: printOptions.previewFirst
                enabled: printOptions.planInfo.sides>0
                onClicked: printOptions.submit(true)
            }
            Button { text: tx("dialog.cancel"); onClicked: printOptions.reject() }
        }
    }

    Dialog {
        id: goToPageDlg
        title: tx("dialog.go_to_page")
        modal: true
        standardButtons: Dialog.NoButton
        width: 380
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: tx("dialog.page_number"); color: textColor }
            SpinBox {
                id: goToPageSpin
                from: 1
                to: Math.max(1, pdfDocument.pageCount)
                value: Math.max(1, pdfDocument.currentPage + 1)
                editable: true
                Layout.fillWidth: true
            }
        }
        onOpened: goToPageSpin.value = Math.max(1, pdfDocument.currentPage + 1)
        footer: DialogButtonBox {
            Button { text: tx("dialog.cancel"); onClicked: goToPageDlg.reject() }
            Button { text: tx("dialog.go"); highlighted: true; onClicked: { navigateToPage(goToPageSpin.value - 1); goToPageDlg.accept() } }
        }
    }

    Dialog {
        id: shortcutsDlg
        title: tx("dialog.shortcuts_title")
        modal: true
        standardButtons: Dialog.NoButton
        width: 700
        height: Math.min(760, win.height - 80)
        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 7
                Label { text: tx("shortcuts.note"); color: mutedColor; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Repeater {
                    model: [
                        ["Ctrl+O", tx("action.open")], ["Ctrl+S", tx("action.save")], ["Ctrl+P", tx("action.print")], ["Ctrl+F", tx("action.find")],
                        ["Ctrl+=", tx("action.zoom_in")], ["Ctrl+-", tx("action.zoom_out")], ["Ctrl+0", tx("action.fit_page")], ["Ctrl+1", tx("action.actual_size")], ["Ctrl+2", tx("action.fit_width")],
                        ["Ctrl+L", tx("action.full_screen")], ["Ctrl+K", tx("action.preferences")], ["Ctrl+Shift+P", tx("action.command_palette")], ["Ctrl+Shift+N", tx("action.go_to_page")],
                        ["Ctrl+Shift+D", tx("action.delete_page")], ["Ctrl+Shift+T", tx("action.add_blank")], ["Ctrl+Shift+I", tx("action.combine")], ["Ctrl+W", tx("action.close_tab")], ["Ctrl+Tab / Ctrl+Shift+Tab", tx("action.next_previous_tab")], ["F4", tx("action.sidebar")],
                        ["V", tx("action.pointer")], ["H", tx("action.hand")], ["T", tx("action.edit_text")], ["U", tx("action.highlight")], ["Shift+U", tx("action.highlight_pen")], ["D", tx("action.draw")], ["C", tx("action.crop")], ["Shift+Y", tx("action.redact")],
                        ["Page Up / Page Down", tx("action.scroll_screen")], ["Ctrl+Page Up / Ctrl+Page Down", tx("action.previous_next_page")], ["Home / End", tx("action.first_last_page")],
                        ["Delete / Backspace", tx("action.delete_selected_object")]
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        height: 34
                        radius: 7
                        color: index % 2 === 0 ? subPanelColor : "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            Label { text: modelData[0]; font.bold: true; color: accentColor; Layout.preferredWidth: 210 }
                            Label { text: modelData[1]; color: textColor; Layout.fillWidth: true }
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: shortcutsDlg.close() } }
    }

    Dialog {
        id: commandDlg
        title: tx("dialog.command_title")
        modal: true
        standardButtons: Dialog.NoButton
        width: 560
        onOpened: {
            commandSearch.clear()
            commandSearch.forceActiveFocus()
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 6
            TextField {
                id: commandSearch
                placeholderText: tx("dialog.command_search")
                Layout.fillWidth: true
            }
            Button { text: tx("action.open"); Layout.fillWidth: true; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); openDlg.open() } }
            Button { text: tx("action.save"); Layout.fillWidth: true; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); pdfDocument.filePath === "" ? saveDlg.open() : pdfDocument.save() } }
            Button { text: tx("action.print"); Layout.fillWidth: true; enabled: printService.available; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); openPrintOptions(false, false) } }
            Button { text: tx("action.find"); Layout.fillWidth: true; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); searchDlg.open() } }
            Button { text: tx("action.compare"); Layout.fillWidth: true; enabled: pdfDocument.filePath !== ""; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); compareDlg.open() } }
            Button { text: tx("action.ocr"); Layout.fillWidth: true; enabled: pdfDocument.filePath !== ""; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); if (requireProvider("qpdf")) ocrDlg.open() } }
            Button { text: tx("action.optimize"); Layout.fillWidth: true; enabled: pdfDocument.filePath !== ""; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); if (requireProvider("qpdf")) { toolOutputDlg.operation = "optimize"; toolOutputDlg.open() } } }
            Button { text: tx("action.safe_flatten"); Layout.fillWidth: true; enabled: pdfDocument.filePath !== ""; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); toolOutputDlg.operation = "safeFlatten"; toolOutputDlg.open() } }
            Button { text: tx("action.preferences"); Layout.fillWidth: true; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); preferencesDlg.open() } }
            Button { text: tx("action.privacy"); Layout.fillWidth: true; visible: commandSearch.text === "" || text.toLowerCase().indexOf(commandSearch.text.toLowerCase()) >= 0; onClicked: { commandDlg.close(); privacyDlg.open() } }
        }
        footer: DialogButtonBox { Button { text: tx("dialog.close"); onClicked: commandDlg.close() } }
    }

    // Acrobat-familiar document shortcuts plus a few cross-application
    // conventions. Single-key tool accelerators can be disabled in Preferences.
    Shortcut { sequences: [StandardKey.New]; onActivated: { documentManager.newTab(); homeVisible = false } }
    Shortcut { sequences: [StandardKey.Open]; onActivated: openDlg.open() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: pdfDocument.filePath === "" ? saveDlg.open() : pdfDocument.save() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: searchDlg.open() }
    Shortcut { sequences: [StandardKey.Print]; enabled: printService.available; onActivated: openPrintOptions(false, false) }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: if (pdfDocument.canUndo) pdfDocument.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: if (pdfDocument.canRedo) pdfDocument.redo() }
    Shortcut { sequences: [StandardKey.Copy]; enabled: !keyboardTextInputActive(); onActivated: selectedText !== "" ? pdfDocument.copyTextToClipboard(selectedText) : pdfDocument.copyPage(pdfDocument.currentPage) }
    // Never steal Backspace/Delete from a TextField. These remove only the
    // selected MaenPDF overlay object while the document canvas has focus.
    Shortcut { sequence: "Delete"; enabled: !keyboardTextInputActive(); onActivated: deleteCurrentSelection() }
    Shortcut { sequence: "Backspace"; enabled: !keyboardTextInputActive(); onActivated: deleteCurrentSelection() }

    Shortcut { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: fitPage() }
    Shortcut { sequence: "Ctrl+1"; onActivated: setZoom(1.0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: fitWidth() }
    Shortcut { sequence: "Ctrl+L"; onActivated: setPdfFullScreen(!pdfFullScreenMode) }
    Shortcut { sequence: "Ctrl+K"; onActivated: preferencesDlg.open() }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: commandDlg.open() }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: goToPageDlg.open() }
    Shortcut { sequence: "Ctrl+Shift+D"; enabled: !pdfDocument.locked && pdfDocument.pageCount > 1; onActivated: pdfDocument.deletePage(pdfDocument.currentPage) }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: pdfDocument.addBlankPage() }
    Shortcut { sequence: "Ctrl+Shift+I"; enabled: !pdfDocument.locked; onActivated: appendDlg.open() }
    Shortcut { sequence: "Ctrl+Shift+L"; onActivated: webPdfImportDlg.open() }
    Shortcut { sequence: "Ctrl+W"; onActivated: requestCloseTab(documentManager.currentIndex) }
    Shortcut { sequence: "Ctrl+Tab"; enabled: documentManager.count > 1 && !keyboardTextInputActive(); onActivated: documentManager.currentIndex = (documentManager.currentIndex + 1) % documentManager.count }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: documentManager.count > 1 && !keyboardTextInputActive(); onActivated: documentManager.currentIndex = (documentManager.currentIndex - 1 + documentManager.count) % documentManager.count }
    Shortcut { sequence: "F4"; onActivated: showSidebar = !showSidebar }

    Shortcut { sequence: "PageDown"; enabled: !keyboardTextInputActive(); onActivated: scrollByScreen(1) }
    Shortcut { sequence: "PageUp"; enabled: !keyboardTextInputActive(); onActivated: scrollByScreen(-1) }
    Shortcut { sequence: "Ctrl+PageDown"; onActivated: navigateToPage(pdfDocument.currentPage + 1) }
    Shortcut { sequence: "Ctrl+PageUp"; onActivated: navigateToPage(pdfDocument.currentPage - 1) }
    Shortcut { sequence: "Right"; enabled: !keyboardTextInputActive(); onActivated: navigateToPage(pdfDocument.currentPage + 1) }
    Shortcut { sequence: "Left"; enabled: !keyboardTextInputActive(); onActivated: navigateToPage(pdfDocument.currentPage - 1) }
    Shortcut { sequence: "Home"; enabled: !keyboardTextInputActive(); onActivated: navigateToPage(0) }
    Shortcut { sequence: "End"; enabled: !keyboardTextInputActive(); onActivated: navigateToPage(pdfDocument.pageCount - 1) }
    Shortcut { sequence: "Escape"; enabled: !keyboardTextInputActive(); onActivated: { if (pdfFullScreenMode) { setPdfFullScreen(false) } else { cancelPendingAction(); clearTextSelection(); clearOverlaySelection(); chooseTool("select") } } }

    Shortcut { sequence: "V"; enabled: canUseSingleKeyShortcut(); onActivated: chooseTool("select") }
    Shortcut { sequence: "H"; enabled: canUseSingleKeyShortcut(); onActivated: chooseTool("hand") }
    Shortcut { sequence: "T"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("text") }
    Shortcut { sequence: "U"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("highlight") }
    Shortcut { sequence: "Shift+U"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("highlightPen") }
    Shortcut { sequence: "D"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("draw") }
    Shortcut { sequence: "C"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("crop") }
    Shortcut { sequence: "Shift+Y"; enabled: canUseSingleKeyShortcut() && !pdfDocument.locked; onActivated: chooseTool("redact") }

    Popup {
        id: toast
        x: (win.width - width) / 2
        y: win.height - height - 45
        z: 2000
        padding: 14
        property string text: ""
        background: Rectangle { radius: 10; color: "#172033" }
        contentItem: Label { color: "white"; text: toast.text; wrapMode: Text.WordWrap; width: Math.min(620, implicitWidth) }
        Timer { running: toast.visible; interval: 3200; onTriggered: toast.close() }
    }

    menuBar: MenuBar {
        visible: !pdfFullScreenMode
        Menu {
            title: tx("menu.file")
            Action { text: tx("action.home"); onTriggered: homeVisible = true }
            Action { text: tx("action.new_tab"); onTriggered: { documentManager.newTab(); homeVisible = false } }
            Action { text: tx("action.open"); onTriggered: openDlg.open() }
            Action { text: tx("action.combine"); enabled: !pdfDocument.locked; onTriggered: appendDlg.open() }
            Action { text: tx("action.import_web_pdf"); onTriggered: webPdfImportDlg.open() }
            MenuSeparator {}
            Action { text: tx("action.save"); onTriggered: pdfDocument.filePath === "" ? saveDlg.open() : pdfDocument.save() }
            Action { text: tx("action.save_as"); onTriggered: saveDlg.open() }
            Menu {
                title: tx("action.export")
                Action { text: tx("action.extract"); onTriggered: extractDlg.open() }
                Action { text: tx("action.export_images"); enabled: pdfDocument.filePath !== ""; onTriggered: exportImagesDlg.open() }
                Action { text: tx("action.safe_flatten"); enabled: pdfDocument.filePath !== ""; onTriggered: { toolOutputDlg.operation = "safeFlatten"; toolOutputDlg.open() } }
            Action { text: tx("action.sanitize_privacy"); enabled: pdfDocument.filePath !== ""; onTriggered: { toolOutputDlg.operation = "safeFlatten"; toolOutputDlg.open() } }
            }
            MenuSeparator {}
            Action { text: tx("action.print"); enabled: printService.available; onTriggered: openPrintOptions(false, false) }
            Action { text: tx("action.print_current"); enabled: printService.available; onTriggered: openPrintOptions(true, false) }
            Action { text: tx("action.print_preview"); enabled: printService.available; onTriggered: openPrintOptions(false, true) }
            MenuSeparator {}
            Action { text: tx("action.properties"); onTriggered: propertiesDlg.open() }
            Action { text: tx("action.close_tab"); onTriggered: requestCloseTab(documentManager.currentIndex) }
            Action { text: tx("action.exit"); onTriggered: win.close() }
        }

        Menu {
            title: tx("menu.edit")
            Action { text: tx("action.undo"); enabled: pdfDocument.canUndo; onTriggered: pdfDocument.undo() }
            Action { text: tx("action.redo"); enabled: pdfDocument.canRedo; onTriggered: pdfDocument.redo() }
            MenuSeparator {}
            Action { text: tx("action.copy_page"); onTriggered: pdfDocument.copyPage(pdfDocument.currentPage) }
            Action { text: tx("action.paste_page"); enabled: pdfDocument.hasPageClipboard; onTriggered: pdfDocument.pastePage(pdfDocument.currentPage) }
            Action { text: tx("action.delete_selected_object"); enabled: selectedAnnotationId !== "" || selectedFormId !== "" || selectedText !== ""; onTriggered: deleteCurrentSelection() }
            Action { text: tx("action.delete_page"); enabled: !pdfDocument.locked && pdfDocument.pageCount > 1; onTriggered: pdfDocument.deletePage(pdfDocument.currentPage) }
            MenuSeparator {}
            Action { text: tx("action.find"); onTriggered: searchDlg.open() }
            Action { text: tx("action.preferences"); onTriggered: preferencesDlg.open() }
        }

        Menu {
            title: tx("menu.view")
            Action { text: tx("action.zoom_in"); onTriggered: zoomIn() }
            Action { text: tx("action.zoom_out"); onTriggered: zoomOut() }
            Action { text: tx("action.actual_size"); onTriggered: setZoom(1.0) }
            Action { text: tx("action.fit_width"); onTriggered: fitWidth() }
            Action { text: tx("action.fit_page"); onTriggered: fitPage() }
            Action { text: tx("action.go_to_page"); onTriggered: goToPageDlg.open() }
            MenuSeparator {}
            Action { text: tx("action.sidebar"); checkable: true; checked: showSidebar; onTriggered: showSidebar = checked }
            Action { text: tx("action.full_screen"); checkable: true; checked: pdfFullScreenMode; onTriggered: setPdfFullScreen(checked) }
            MenuSeparator {}
            Action { text: tx("action.dark_mode"); checkable: true; checked: appSettings.darkMode; onTriggered: appSettings.darkMode = checked }
            Action { text: tx("action.adaptive_performance"); checkable: true; checked: appSettings.adaptivePerformance; onTriggered: appSettings.adaptivePerformance = checked }
            Action { text: tx("action.low_memory"); checkable: true; checked: appSettings.lowMemoryMode; enabled: !appSettings.adaptivePerformance; onTriggered: appSettings.lowMemoryMode = checked }
        }

        Menu {
            title: tx("menu.document")
            Action { text: tx("action.combine"); enabled: !pdfDocument.locked; onTriggered: appendDlg.open() }
            Action { text: tx("action.compare"); enabled: pdfDocument.filePath !== ""; onTriggered: compareDlg.open() }
            Action { text: tx("action.ocr"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) ocrDlg.open() } }
            MenuSeparator {}
            Action { text: tx("action.optimize"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) { toolOutputDlg.operation = "optimize"; toolOutputDlg.open() } } }
            Action { text: tx("action.linearize"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) { toolOutputDlg.operation = "linearize"; toolOutputDlg.open() } } }
            Action { text: tx("action.repair"); enabled: pdfDocument.filePath !== ""; onTriggered: { toolOutputDlg.operation = "repair"; toolOutputDlg.open() } }
            Action {
                text: tx("action.check")
                enabled: pdfDocument.filePath !== ""
                onTriggered: pdfTools.startCheckPdf(pdfDocument.filePath)
            }
            Action { text: tx("action.properties"); onTriggered: propertiesDlg.open() }
        }

        Menu {
            title: tx("menu.pages")
            Action { text: tx("action.add_blank"); enabled: !pdfDocument.locked; onTriggered: pdfDocument.addBlankPage() }
            Action { text: tx("action.duplicate"); enabled: !pdfDocument.locked; onTriggered: pdfDocument.duplicatePage(pdfDocument.currentPage) }
            Action { text: tx("action.move_page_up"); enabled: !pdfDocument.locked && pdfDocument.currentPage > 0; onTriggered: pdfDocument.movePage(pdfDocument.currentPage, pdfDocument.currentPage - 1) }
            Action { text: tx("action.move_page_down"); enabled: !pdfDocument.locked && pdfDocument.currentPage < pdfDocument.pageCount - 1; onTriggered: pdfDocument.movePage(pdfDocument.currentPage, pdfDocument.currentPage + 1) }
            Action { text: tx("action.rotate_clockwise"); enabled: !pdfDocument.locked; onTriggered: pdfDocument.rotatePage(pdfDocument.currentPage, 90) }
            Action { text: tx("action.crop"); enabled: !pdfDocument.locked; onTriggered: chooseTool("crop") }
            Action { text: tx("action.extract"); onTriggered: extractDlg.open() }
            Action { text: tx("action.split"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) splitDlg.open() } }
            Action { text:tx("tools.page_plan"); enabled:pdfDocument.filePath!=="" && !pdfDocument.modified && !pdfTools.busy; onTriggered:{if(requireProvider("qpdf")) pageSelectionDlg.begin()} }
            MenuSeparator {}
            Action { text: tx("action.add_page_numbers"); enabled: !pdfDocument.locked; onTriggered: pdfDocument.addPageNumbers() }
            Action { text: tx("action.bates"); enabled: !pdfDocument.locked; onTriggered: batesDlg.open() }
            Action { text: tx("action.delete_page"); enabled: !pdfDocument.locked && pdfDocument.pageCount > 1; onTriggered: pdfDocument.deletePage(pdfDocument.currentPage) }
        }

        Menu {
            title: tx("menu.comment")
            Action { text: tx("action.pointer"); onTriggered: chooseTool("select") }
            Action { text: tx("action.hand"); onTriggered: chooseTool("hand") }
            Action { text: tx("action.edit_text"); enabled: !pdfDocument.locked; onTriggered: chooseTool("text") }
            Action { text: tx("action.highlight"); enabled: !pdfDocument.locked; onTriggered: chooseTool("highlight") }
            Action { text: tx("action.highlight_pen"); enabled: !pdfDocument.locked; onTriggered: chooseTool("highlightPen") }
            Action { text: tx("action.draw"); enabled: !pdfDocument.locked; onTriggered: chooseTool("draw") }
            Action { text: tx("action.insert_image"); enabled: !pdfDocument.locked; onTriggered: imageDlg.open() }
            Action { text: tx("action.signature"); enabled: !pdfDocument.locked; onTriggered: signatureDlg.open() }
            MenuSeparator {}
            Action { text: tx("action.watermark"); enabled: !pdfDocument.locked; onTriggered: waterDlg.open() }
            Action { text: tx("action.add_page_numbers"); enabled: !pdfDocument.locked; onTriggered: pdfDocument.addPageNumbers() }
        }

        Menu {
            title: tx("menu.forms")
            Action { text: tx("action.form_fill"); enabled: !pdfDocument.locked; onTriggered: chooseTool("formFill") }
            MenuSeparator {}
            Action { text: tx("action.form_text_field"); enabled: !pdfDocument.locked; onTriggered: chooseTool("formText") }
            Action { text: tx("action.form_checkbox"); enabled: !pdfDocument.locked; onTriggered: chooseTool("formCheckbox") }
            Action { text: tx("action.form_radio"); enabled: !pdfDocument.locked; onTriggered: chooseTool("formRadio") }
            Action { text: tx("action.form_dropdown"); enabled: !pdfDocument.locked; onTriggered: chooseTool("formDropdown") }
        }

        Menu {
            title: tx("menu.protect")
            Action { text: tx("action.password_permissions"); onTriggered: { if (requireProvider("qpdf")) securityDlg.open() } }
            Action { text: tx("action.decrypt"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) decryptDlg.open() } }
            Action { text: tx("action.redact"); enabled: !pdfDocument.locked; onTriggered: chooseTool("redact") }
            Action { text: tx("action.safe_flatten"); enabled: pdfDocument.filePath !== ""; onTriggered: { toolOutputDlg.operation = "safeFlatten"; toolOutputDlg.open() } }
            Action { text: tx("action.lock_session"); onTriggered: pdfDocument.setLocked(!pdfDocument.locked) }
            MenuSeparator {}
            Action { text: tx("action.digital_signature"); enabled: false }
        }

        Menu {
            title: tx("menu.convert")
            Action { text: tx("action.export_images"); enabled: pdfDocument.filePath !== ""; onTriggered: exportImagesDlg.open() }
            Action { text: tx("action.image_to_pdf"); onTriggered: imageToPdfInputDlg.open() }
            Action { text: tx("book.create"); enabled: pdfDocument.filePath !== "" && !pdfTools.busy; onTriggered: { bookInputMode = "pdf"; bookOptionsDlg.open() } }
            Action { text: tx("book.from_images"); enabled: !pdfTools.busy; onTriggered: bookImagesDlg.open() }
            Action { text: tx("book.from_folder"); enabled: !pdfTools.busy; onTriggered: bookImageSourceDlg.open() }
            Action { text: tx("book.from_archive"); enabled: !pdfTools.busy; onTriggered: bookArchiveDlg.open() }
            Action { text: tx("book.open"); enabled: !pdfTools.busy; onTriggered: { if (Qt.platform.os==="android") localBookProjectsDlg.open(); else bookOpenDlg.open() } }
            Action { text: tx("book.backup_verify"); enabled: !pdfTools.busy; onTriggered: bookBackupVerifyDlg.open() }
            Action { text: tx("action.office_to_pdf"); onTriggered: { if (requireProvider("libreOffice")) officeInputDlg.open() } }
            Action { text: tx("action.ocr"); enabled: pdfDocument.filePath !== ""; onTriggered: { if (requireProvider("qpdf")) ocrDlg.open() } }
        }

        Menu {
            title: tx("menu.tools")
            Action { text: tx("action.command_palette"); onTriggered: commandDlg.open() }
            Action { text: tx("action.providers"); onTriggered: providersDlg.open() }
            Action { text: tx("action.compare"); enabled: pdfDocument.filePath !== ""; onTriggered: compareDlg.open() }
            Action { text: tx("action.check"); enabled: pdfDocument.filePath !== ""; onTriggered: pdfTools.startCheckPdf(pdfDocument.filePath) }
            Action { text: tx("action.batch_optimize"); enabled: !pdfTools.busy; onTriggered: { if (requireProvider("qpdf")) batchOptimizeFilesDlg.open() } }
        }

        Menu {
            title: tx("menu.window")
            Action { text: tx("action.next_tab"); enabled: documentManager.count > 1; onTriggered: documentManager.currentIndex = (documentManager.currentIndex + 1) % documentManager.count }
            Action { text: tx("action.previous_tab"); enabled: documentManager.count > 1; onTriggered: documentManager.currentIndex = (documentManager.currentIndex - 1 + documentManager.count) % documentManager.count }
            Action { text: tx("action.close_tab"); onTriggered: requestCloseTab(documentManager.currentIndex) }
            Action { text: tx("action.close_other_tabs"); enabled: documentManager.count > 1 && !documentManager.hasModifiedDocuments; onTriggered: documentManager.closeOtherTabs(documentManager.currentIndex) }
        }

        Menu {
            title: tx("menu.language")
            Action { text: tx("language.english"); checkable: true; checked: i18n.language === "en"; onTriggered: i18n.language = "en" }
            Action { text: tx("language.arabic"); checkable: true; checked: i18n.language === "ar"; onTriggered: i18n.language = "ar" }
        }

        Menu {
            title: tx("menu.help")
            Action { text: tx("action.command_palette"); onTriggered: commandDlg.open() }
            Action { text: tx("action.keyboard_shortcuts"); onTriggered: shortcutsDlg.open() }
            Action { text: tx("action.check_updates"); onTriggered: { updateManager.check(); updateDialog.open() } }
            Action { text: tx("action.project_page"); onTriggered: appSettings.openProjectPage() }
            Action { text: tx("action.privacy"); onTriggered: privacyDlg.open() }
            Action { text: tx("action.support"); enabled: appSettings.supportAvailable; onTriggered: appSettings.openSupportPage() }
            Action { text: tx("action.about"); onTriggered: aboutDlg.open() }
        }
    }

    header: Rectangle {
        visible: !pdfFullScreenMode
        height: visible ? 154 : 0
        color: panelColor
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: appSettings.darkMode ? "#18243a" : "#f0f6ff" }
            GradientStop { position: 0.5; color: appSettings.darkMode ? "#211f3a" : "#f8f5ff" }
            GradientStop { position: 1.0; color: appSettings.darkMode ? "#12333a" : "#eefcff" }
        }
        border.color: borderColor
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 4
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: accentColor }
                GradientStop { position: 0.25; color: accentViolet }
                GradientStop { position: 0.50; color: accentCyan }
                GradientStop { position: 0.75; color: accentEmerald }
                GradientStop { position: 1.0; color: accentAmber }
            }
            z: 5
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 58
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 10
                Rectangle {
                    width: 38
                    height: 38
                    radius: 11
                    color: accentColor
                    Label { anchors.centerIn: parent; text: "◈"; font.pixelSize: 25; font.bold: true; color: "white" }
                }
                Column {
                    Label { text: tx("app.brand"); font.bold: true; font.pixelSize: 16; color: textColor }
                    Label { text: tx("app.professional"); font.pixelSize: 9; font.letterSpacing: 1.5; color: mutedColor }
                }
                Rectangle { width: 1; height: 32; color: borderColor }
                ToolButton { text: tx("action.home"); onClicked: homeVisible = true }
                ToolButton { text: tx("action.new_tab"); onClicked: { documentManager.newTab(); homeVisible = false } }
                ToolButton { text: tx("action.open"); onClicked: openDlg.open() }
                ToolButton { text: tx("action.import_web_pdf"); onClicked: webPdfImportDlg.open() }
                ToolButton { text: tx("action.save"); onClicked: pdfDocument.filePath === "" ? saveDlg.open() : pdfDocument.save() }
                ToolButton { text: tx("action.print"); enabled: printService.available; onClicked: openPrintOptions(false, false) }
                ToolButton { text: tx("dialog.find"); onClicked: searchDlg.open() }
                Item { Layout.fillWidth: true }
                Label { text: displayDocumentTitle(); color: mutedColor; elide: Text.ElideMiddle; Layout.maximumWidth: 330 }
                Button { text: tx("action.protect"); onClicked: { if (requireProvider("qpdf")) securityDlg.open() } }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: appSettings.darkMode ? "#172338" : "#f5f8ff"
                border.color: borderColor
                ListView {
                    id: tabsView
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    orientation: ListView.Horizontal
                    spacing: 4
                    clip: true
                    model: documentManager.tabs
                    delegate: Rectangle {
                        required property var modelData
                        width: Math.min(230, Math.max(130, tabRow.implicitWidth + 20))
                        height: 36
                        radius: 7
                        color: modelData.index === documentManager.currentIndex ? panelColor : "transparent"
                        border.color: modelData.index === documentManager.currentIndex ? borderColor : "transparent"
                        RowLayout {
                            id: tabRow
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 4
                            Label {
                                Layout.fillWidth: true
                                text: (modelData.modified ? "• " : "") + modelData.title
                                color: textColor
                                elide: Text.ElideMiddle
                            }
                            ToolButton { text: "×"; onClicked: requestCloseTab(modelData.index) }
                        }
                        TapHandler { onTapped: { documentManager.currentIndex = modelData.index; homeVisible = false } }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: appSettings.darkMode ? "#132b31" : "#f2fbfc"
                border.color: borderColor
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 5
                    Button {
                        text: "↶  " + tx("action.undo")
                        enabled: pdfDocument.canUndo
                        font.bold: true
                        palette.buttonText: enabled ? "white" : mutedColor
                        background: Rectangle { radius: 9; color: parent.enabled ? accentViolet : (appSettings.darkMode ? "#253047" : "#e8ebf1"); border.color: parent.enabled ? "#9b6cf0" : borderColor }
                        onClicked: pdfDocument.undo()
                    }
                    Button {
                        text: "↷  " + tx("action.redo")
                        enabled: pdfDocument.canRedo
                        font.bold: true
                        palette.buttonText: enabled ? "white" : mutedColor
                        background: Rectangle { radius: 9; color: parent.enabled ? accentCyan : (appSettings.darkMode ? "#253047" : "#e8ebf1"); border.color: parent.enabled ? "#22b8d6" : borderColor }
                        onClicked: pdfDocument.redo()
                    }
                    Rectangle { width: 1; height: 30; color: borderColor }

                    Button {
                        id: pointerToolButton
                        text: tx("action.pointer"); checkable: true; checked: tool === "select"; onClicked: chooseTool("select")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: pointerToolButton.checked ? pointerColor : (pointerToolButton.hovered ? (appSettings.darkMode ? "#24364f" : "#e8f0ff") : "transparent"); border.color: pointerToolButton.checked ? pointerColor : borderColor }
                    }
                    Button {
                        id: handToolButton
                        text: tx("action.hand"); checkable: true; checked: tool === "hand"; onClicked: chooseTool("hand")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: handToolButton.checked ? accentCyan : (handToolButton.hovered ? (appSettings.darkMode ? "#153d47" : "#e4f8fb") : "transparent"); border.color: handToolButton.checked ? accentCyan : borderColor }
                    }
                    Button {
                        id: textToolButton
                        text: tx("action.edit_text"); checkable: true; checked: tool === "text"; enabled: !pdfDocument.locked; onClicked: chooseTool("text")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: textToolButton.checked ? textToolColor : (textToolButton.hovered ? (appSettings.darkMode ? "#33235c" : "#f1eafe") : "transparent"); border.color: textToolButton.checked ? textToolColor : borderColor }
                    }
                    Button {
                        id: highlightToolButton
                        text: tx("action.highlight"); checkable: true; checked: tool === "highlight"; enabled: !pdfDocument.locked; onClicked: chooseTool("highlight")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: highlightToolButton.checked ? highlightToolColor : (highlightToolButton.hovered ? (appSettings.darkMode ? "#4b3719" : "#fff4d6") : "transparent"); border.color: highlightToolButton.checked ? highlightToolColor : borderColor }
                    }
                    Button {
                        id: highlightPenToolButton
                        text: tx("action.highlight_pen"); checkable: true; checked: tool === "highlightPen"; enabled: !pdfDocument.locked; onClicked: chooseTool("highlightPen")
                        palette.buttonText: checked ? "#172033" : textColor
                        background: Rectangle { radius: 8; color: highlightPenToolButton.checked ? highlightColor : (highlightPenToolButton.hovered ? (appSettings.darkMode ? "#4b3719" : "#fff8dc") : "transparent"); border.color: highlightPenToolButton.checked ? highlightColor : borderColor }
                    }
                    Button {
                        id: drawToolButton
                        text: tx("action.draw"); checkable: true; checked: tool === "draw"; enabled: !pdfDocument.locked; onClicked: chooseTool("draw")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: drawToolButton.checked ? drawToolColor : (drawToolButton.hovered ? (appSettings.darkMode ? "#153d47" : "#e4f8fb") : "transparent"); border.color: drawToolButton.checked ? drawToolColor : borderColor }
                    }
                    Button {
                        id: redactToolButton
                        text: tx("action.redact"); checkable: true; checked: tool === "redact"; enabled: !pdfDocument.locked; onClicked: chooseTool("redact")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: redactToolButton.checked ? redactToolColor : (redactToolButton.hovered ? (appSettings.darkMode ? "#4a2025" : "#feecec") : "transparent"); border.color: redactToolButton.checked ? redactToolColor : borderColor }
                    }
                    Button {
                        id: cropToolButton
                        text: tx("action.crop"); checkable: true; checked: tool === "crop"; enabled: !pdfDocument.locked; onClicked: chooseTool("crop")
                        palette.buttonText: checked ? "white" : textColor
                        background: Rectangle { radius: 8; color: cropToolButton.checked ? cropToolColor : (cropToolButton.hovered ? (appSettings.darkMode ? "#173f34" : "#e7f8f1") : "transparent"); border.color: cropToolButton.checked ? cropToolColor : borderColor }
                    }

                    Rectangle { width: 1; height: 30; color: borderColor }
                    Label {
                        text: toolHint()
                        color: tool === "redact" ? redactToolColor : tool === "crop" ? cropToolColor : tool === "draw" ? drawToolColor : (tool === "highlight" || tool === "highlightPen") ? highlightToolColor : tool === "text" ? textToolColor : tool === "hand" ? accentCyan : pointerColor
                        font.pixelSize: 11
                        Layout.maximumWidth: 215
                        elide: Text.ElideRight
                    }
                    Button { visible: selectedText !== ""; text: tx("action.copy_text"); onClicked: pdfDocument.copyTextToClipboard(selectedText) }
                    Button { visible: selectedText !== "" && selectedTextPage >= 0; text: tx("action.highlight_selection"); onClicked: { pdfDocument.addHighlightRects(selectedTextPage, selectedTextRects, highlightColor.toString(), highlightOpacity); clearTextSelection() } }
                    Button {
                        visible: selectedAnnotationId !== ""
                        text: tx("action.edit_selected_text")
                        onClicked: { editTextDlg.page = selectedAnnotationPage; editTextDlg.annotationId = selectedAnnotationId; editTextDlg.open() }
                    }
                    Button {
                        visible: selectedAnnotationId !== ""
                        text: tx("action.text_smaller")
                        onClicked: {
                            var d = pdfDocument.textAnnotation(selectedAnnotationPage, selectedAnnotationId)
                            if (d && d.id) pdfDocument.resizeTextAnnotation(selectedAnnotationPage, selectedAnnotationId, Math.max(8, d.fontSize - 2))
                        }
                    }
                    Button {
                        visible: selectedAnnotationId !== ""
                        text: tx("action.text_larger")
                        onClicked: {
                            var d = pdfDocument.textAnnotation(selectedAnnotationPage, selectedAnnotationId)
                            if (d && d.id) pdfDocument.resizeTextAnnotation(selectedAnnotationPage, selectedAnnotationId, Math.min(144, d.fontSize + 2))
                        }
                    }
                    Button { visible: selectedAnnotationId !== "" || selectedFormId !== ""; text: tx("action.delete_selected_object"); onClicked: deleteCurrentSelection() }
                    Button { visible: pendingActionPage >= 0; text: tx("action.apply"); highlighted: true; onClicked: applyPendingAction() }
                    Button { visible: pendingActionPage >= 0; text: tx("dialog.cancel"); onClicked: cancelPendingAction() }

                    RowLayout {
                        visible: tool === "highlight" || tool === "highlightPen"
                        spacing: 4
                        Label { text: tx("tool.highlight_color"); color: mutedColor; font.pixelSize: 10 }
                        Repeater {
                            model: availableHighlightColors
                            delegate: Rectangle {
                                required property string modelData
                                width: 19; height: 19; radius: 9.5
                                color: modelData
                                border.width: highlightColor.toString().toLowerCase() === modelData.toLowerCase() ? 3 : 1
                                border.color: highlightColor.toString().toLowerCase() === modelData.toLowerCase() ? "white" : borderColor
                                TapHandler { onTapped: highlightColor = modelData }
                            }
                        }
                        Button {
                            text: "+"
                            width: 24; height: 24
                            font.bold: true
                            ToolTip.visible: hovered
                            ToolTip.text: tx("tool.more_colors")
                            onClicked: highlightColorDialog.open()
                        }
                        Label { text: tx("tool.opacity"); color: mutedColor; font.pixelSize: 10 }
                        Slider { from: 15; to: 75; stepSize: 1; value: highlightOpacity; Layout.preferredWidth: 72; onMoved: highlightOpacity = Math.round(value) }
                        Slider { visible: tool === "highlightPen"; from: 8; to: 34; stepSize: 1; value: highlightPenWidth; Layout.preferredWidth: 72; onMoved: highlightPenWidth = value }
                    }

                    RowLayout {
                        visible: tool === "draw"
                        spacing: 4
                        Label { text: tx("tool.brush"); color: mutedColor; font.pixelSize: 10 }
                        Rectangle { width: 18; height: 18; radius: 9; color: "#2563eb"; border.color: drawColor.toString() === "#2563eb" ? "white" : borderColor; TapHandler { onTapped: drawColor = "#2563eb" } }
                        Rectangle { width: 18; height: 18; radius: 9; color: "#111827"; border.color: drawColor.toString() === "#111827" ? "white" : borderColor; TapHandler { onTapped: drawColor = "#111827" } }
                        Rectangle { width: 18; height: 18; radius: 9; color: "#dc2626"; border.color: drawColor.toString() === "#dc2626" ? "white" : borderColor; TapHandler { onTapped: drawColor = "#dc2626" } }
                        Slider { from: 1; to: 10; value: drawWidth; Layout.preferredWidth: 82; onMoved: drawWidth = value }
                    }
                    Item { Layout.fillWidth: true }
                    ToolButton { text: tx("action.fit_width"); onClicked: fitWidth() }
                    ToolButton { text: "−"; onClicked: zoomOut() }
                    Label { text: i18n.number(Math.round(zoom * 100)) + "%"; Layout.preferredWidth: 54; horizontalAlignment: Text.AlignHCenter; color: textColor }
                    ToolButton { text: "+"; onClicked: zoomIn() }
                }
            }
        }
    }

    ColorDialog {
        id: highlightColorDialog
        title: tx("tool.more_colors")
        onAccepted: addCustomHighlightColor(selectedColor)
    }

    footer: Rectangle {
        visible: !pdfFullScreenMode
        height: visible ? 32 : 0
        color: panelColor
        border.color: borderColor
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            Label { text: i18n.number(pdfDocument.currentPage + 1) + " / " + i18n.number(pdfDocument.pageCount); color: textColor }
            Label { text: pdfDocument.locked ? tx("status.editing_locked") : tx("status.ready"); color: pdfDocument.locked ? "#f59e0b" : mutedColor }
            Label {
                text: tx("status.performance_profile", [performanceProfileLabel()])
                color: appSettings.performanceProfile === "eco" ? accentEmerald : appSettings.performanceProfile === "performance" ? accentViolet : accentColor
            }
            Item { Layout.fillWidth: true }
            Label { text: pdfDocument.modified ? tx("status.unsaved") : tx("status.saved"); color: mutedColor }
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: homeVisible ? 0 : 1

        Rectangle {
            color: appSettings.darkMode ? "#111827" : "#f4f6f9"
            gradient: Gradient {
                GradientStop { position: 0.0; color: appSettings.darkMode ? "#101827" : "#f7faff" }
                GradientStop { position: 0.45; color: appSettings.darkMode ? "#151a2d" : "#fbf9ff" }
                GradientStop { position: 1.0; color: appSettings.darkMode ? "#102529" : "#f3fcfb" }
            }
            Rectangle { anchors.right: parent.right; anchors.top: parent.top; anchors.rightMargin: -90; anchors.topMargin: -110; width: 360; height: 360; radius: 180; color: accentViolet; opacity: appSettings.darkMode ? 0.10 : 0.055 }
            Rectangle { anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.leftMargin: -110; anchors.bottomMargin: -140; width: 420; height: 420; radius: 210; color: accentCyan; opacity: appSettings.darkMode ? 0.09 : 0.05 }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.top; anchors.topMargin: 40; width: 160; height: 160; radius: 80; color: accentRose; opacity: appSettings.darkMode ? 0.035 : 0.025 }
            ScrollView {
                anchors.fill: parent
                contentWidth: availableWidth
                ColumnLayout {
                    width: Math.min(980, parent.width - 40)
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 42
                    spacing: 18
                    Label { text: tx("home.title", [Qt.application.version]); font.pixelSize: 32; font.bold: true; color: textColor; Layout.alignment: Qt.AlignHCenter }
                    Label { text: tx("home.subtitle"); font.pixelSize: 15; color: mutedColor; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 12
                        Button { text: tx("home.open"); highlighted: true; onClicked: openDlg.open() }
                        Button { text: tx("home.new"); onClicked: { documentManager.newTab(); homeVisible = false } }
                        Button { text: tx("home.image_pdf"); onClicked: imageToPdfInputDlg.open() }
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: borderColor }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: tx("home.recent"); font.pixelSize: 18; font.bold: true; color: textColor }
                        Item { Layout.fillWidth: true }
                        Button { text: tx("home.clear_recent"); enabled: appSettings.recentFiles.length > 0; onClicked: appSettings.clearRecentFiles() }
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(340, Math.max(80, contentHeight))
                        model: appSettings.recentFiles
                        clip: true
                        spacing: 4
                        delegate: ItemDelegate {
                            required property var modelData
                            width: ListView.view.width
                            enabled: modelData.exists
                            contentItem: Column {
                                spacing: 2
                                Label { text: modelData.name; color: textColor; font.bold: true; elide: Text.ElideMiddle; width: parent.width }
                                Label { text: modelData.path; color: mutedColor; font.pixelSize: 11; elide: Text.ElideMiddle; width: parent.width }
                            }
                            onClicked: {
                                documentManager.openDocument(modelData.path)
                                homeVisible = false
                            }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 130
                        radius: 12
                        color: panelColor
                        border.color: borderColor
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 18
                            ColumnLayout {
                                Layout.fillWidth: true
                                Label { text: tx("home.privacy_heading"); font.bold: true; font.pixelSize: 17; color: textColor }
                                Label { text: tx("home.privacy_body"); wrapMode: Text.WordWrap; color: mutedColor; Layout.fillWidth: true }
                            }
                            Button { text: tx("action.privacy"); onClicked: privacyDlg.open() }
                        }
                    }
                }
            }
        }

        SplitView {
            orientation: Qt.Horizontal

            Rectangle {
                visible: showSidebar && !pdfFullScreenMode
                SplitView.preferredWidth: visible ? 238 : 0
                SplitView.minimumWidth: visible ? 170 : 0
                color: subPanelColor
                gradient: Gradient {
                    GradientStop { position: 0.0; color: appSettings.darkMode ? "#172235" : "#f8fbff" }
                    GradientStop { position: 1.0; color: appSettings.darkMode ? "#18252e" : "#f5fbfa" }
                }
                border.color: borderColor
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        Label { text: tx("section.pages"); font.bold: true; color: mutedColor }
                        Item { Layout.fillWidth: true }
                        ToolButton { text: "＋"; onClicked: pdfDocument.addBlankPage() }
                    }
                    ListView {
                        id: thumbs
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        model: pdfDocument.pages
                        clip: true
                        // Do not bind ListView.currentIndex to the document page:
                        // Qt may auto-scroll the thumbnail strip whenever the visible
                        // page changes. Highlighting is done in the delegate instead.
                        delegate: Item {
                            required property int index
                            required property string pageImage
                            width: thumbs.width
                            height: 190
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 5
                                color: index === pdfDocument.currentPage ? (appSettings.darkMode ? "#1e3a5f" : "#e7efff") : "transparent"
                                radius: 8
                                border.color: index === pdfDocument.currentPage ? "#91aff0" : "transparent"
                            }
                            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 12; width: 104; height: 147; color: "white"; radius: 2; border.color: "#d9dee8" }
                            Image { source: pageImage; anchors.horizontalCenter: parent.horizontalCenter; y: 12; width: 104; height: 147; sourceSize.width: 104; sourceSize.height: 147; fillMode: Image.PreserveAspectFit; cache: false; asynchronous: true }
                            Label { text: i18n.number(index + 1); color: textColor; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 6 }
                            TapHandler { onTapped: navigateToPage(index) }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 7
                        Button { text: tx("action.copy"); onClicked: pdfDocument.copyPage(pdfDocument.currentPage) }
                        Button { text: tx("action.paste"); enabled: pdfDocument.hasPageClipboard; onClicked: pdfDocument.pastePage(pdfDocument.currentPage) }
                        Button { text: tx("action.delete_page"); enabled: pdfDocument.pageCount > 1; onClicked: pdfDocument.deletePage(pdfDocument.currentPage) }
                    }
                }
            }

            Rectangle {
                SplitView.fillWidth: true
                color: canvasColor
                gradient: Gradient {
                    GradientStop { position: 0.0; color: appSettings.darkMode ? "#0b1020" : "#e8edf5" }
                    GradientStop { position: 1.0; color: appSettings.darkMode ? "#111827" : "#d7deea" }
                }

                ListView {
                    id: documentView
                    anchors.fill: parent
                    anchors.bottomMargin: pageNavigation.height
                    orientation: ListView.Vertical
                    flickableDirection: Flickable.AutoFlickIfNeeded
                    spacing: 18
                    clip: true
                    reuseItems: true
                    cacheBuffer: zoomRenderTimer.running ? 0 : Math.round(Math.max(0, height) *
                                 (appSettings.performanceProfile === "eco" ? 0.20
                                  : appSettings.performanceProfile === "performance" ? 1.0 : 0.55))
                    model: pdfDocument.pages
                    // currentIndex is intentionally not bound to currentPage. A
                    // binding here makes ListView try to reposition itself when
                    // Pointer/Text/Draw simply changes the active page.
                    highlightFollowsCurrentItem: false
                    boundsBehavior: Flickable.StopAtBounds
                    flickDeceleration: 2200
                    maximumFlickVelocity: 4200
                    contentWidth: Math.max(width, pdfDocument.pages.maxPageWidth() * zoom + 100)
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                    onContentYChanged: {
                        if (positioningPage || count <= 0)
                            return
                        var probeX = contentX + Math.max(1, width / 2)
                        var probeY = contentY + Math.max(1, height / 2)
                        var idx = indexAt(probeX, probeY)
                        if (idx < 0)
                            idx = indexAt(contentX + 20, contentY + 20)
                        if (idx >= 0 && idx !== pdfDocument.currentPage)
                            pdfDocument.currentPage = idx
                    }

                    delegate: Item {
                        id: pageDelegate
                        required property int index
                        required property string pageImage
                        required property real pageWidth
                        required property real pageHeight
                        width: documentView.contentWidth
                        height: Math.max(80, pageHeight * zoom + 28)
                        property real pressX: 0
                        property real pressY: 0
                        property real handStartContentX: 0
                        property real handStartContentY: 0
                        property var localInkPoints: []
                        property bool drawingInk: false
                        property int paintedInkPoints: 0
                        property bool clearInkCanvas: false

                        function normalizedRect(x1, y1, x2, y2) {
                            var left = Math.max(0, Math.min(x1, x2) / Math.max(1, pageSurface.width))
                            var top = Math.max(0, Math.min(y1, y2) / Math.max(1, pageSurface.height))
                            var right = Math.min(1, Math.max(x1, x2) / Math.max(1, pageSurface.width))
                            var bottom = Math.min(1, Math.max(y1, y2) / Math.max(1, pageSurface.height))
                            return ({"x": left, "y": top, "w": Math.max(0, right - left), "h": Math.max(0, bottom - top)})
                        }

                        function finishTextDrag(mouse, makeHighlight) {
                            var distance = Math.abs(mouse.x - pressX) + Math.abs(mouse.y - pressY)
                            if (distance < 6) {
                                if (!makeHighlight)
                                    clearTextSelection()
                                return
                            }
                            var result = pdfDocument.textSelection(index,
                                                                   pressX / Math.max(1, pageSurface.width),
                                                                   pressY / Math.max(1, pageSurface.height),
                                                                   mouse.x / Math.max(1, pageSurface.width),
                                                                   mouse.y / Math.max(1, pageSurface.height))
                            if (!result.valid || !result.text || result.rects.length === 0) {
                                if (makeHighlight) {
                                    var fallbackRect = pageDelegate.normalizedRect(pressX, pressY, mouse.x, mouse.y)
                                    if (fallbackRect.w >= 0.005 && fallbackRect.h >= 0.005)
                                        pdfDocument.addHighlightRects(index, [fallbackRect], highlightColor.toString(), highlightOpacity)
                                } else {
                                    clearTextSelection()
                                }
                                return
                            }
                            if (makeHighlight) {
                                pdfDocument.addHighlightRects(index, result.rects, highlightColor.toString(), highlightOpacity)
                                clearTextSelection()
                            } else {
                                selectedText = result.text
                                selectedTextRects = result.rects
                                selectedTextPage = index
                            }
                        }

                        Rectangle {
                            id: pageShadow
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 8
                            width: pageSurface.width + 10
                            height: pageSurface.height + 10
                            radius: 6
                            color: appSettings.darkMode ? "#50000000" : "#24000000"
                        }

                        Rectangle {
                            id: pageSurface
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 4
                            width: Math.max(40, pageWidth * zoom)
                            height: Math.max(50, pageHeight * zoom)
                            color: "white"
                            border.width: index === pdfDocument.currentPage ? 2 : 1
                            border.color: index === pdfDocument.currentPage ? accentColor : (appSettings.darkMode ? "#334155" : "#cbd3df")
                            radius: 2
                            clip: true

                            Image {
                                id: pageImg
                                anchors.fill: parent
                                fillMode: Image.Stretch
                                cache: false
                                asynchronous: true
                                sourceSize.width: Math.max(64, Math.round(pageWidth * renderZoom))
                                sourceSize.height: Math.max(64, Math.round(pageHeight * renderZoom))
                                // pageImage already contains this page's revision. Do not bind
                                // every visible page to the global model revision: one Draw/Highlight
                                // must never trigger a re-render of all neighboring pages.
                                source: pageImage
                            }

                            Image {
                                id: pageFallback
                                anchors.fill: parent
                                source: pageImg.status === Image.Error ? pageDelegate.pageImage : ""
                                sourceSize.width: 104
                                sourceSize.height: 147
                                fillMode: Image.Stretch
                                cache: false
                                asynchronous: true
                            }

                            BusyIndicator {
                                anchors.centerIn: parent
                                running: pageImg.status === Image.Loading || pageFallback.status === Image.Loading
                                visible: running
                            }

                            Label {
                                anchors.centerIn: parent
                                width: Math.max(0, Math.min(parent.width - 16, implicitWidth))
                                visible: pageFallback.status === Image.Error
                                text: tx("status.page_render_failed")
                                color: "#374151"
                                wrapMode: Text.WordWrap
                            }

                            Repeater {
                                model: selectedTextPage === index ? selectedTextRects : []
                                delegate: Rectangle {
                                    required property var modelData
                                    x: modelData.x * pageSurface.width
                                    y: modelData.y * pageSurface.height
                                    width: modelData.w * pageSurface.width
                                    height: modelData.h * pageSurface.height
                                    color: "#553b82f6"
                                    border.color: "#7aa8ff"
                                    border.width: 1
                                }
                            }

                            Repeater {
                                model: {
                                    var revisionDependency = pdfDocument.pages.modelRevision
                                    return pdfDocument.textAnnotations(index)
                                }
                                delegate: Rectangle {
                                    id: textOverlaySelection
                                    required property var modelData
                                    z: 32
                                    x: modelData.x * pageSurface.width
                                    y: modelData.y * pageSurface.height
                                    width: Math.max(22, modelData.w * pageSurface.width)
                                    height: Math.max(18, modelData.h * pageSurface.height)
                                    radius: 3
                                    color: selectedAnnotationPage === pageDelegate.index && selectedAnnotationId === modelData.id ? "#203b82f6" : "transparent"
                                    border.width: selectedAnnotationPage === pageDelegate.index && selectedAnnotationId === modelData.id ? 2 : 0
                                    border.color: accentColor
                                    visible: tool === "select"

                                    MouseArea {
                                        id: moveTextArea
                                        anchors.fill: parent
                                        enabled: tool === "select"
                                        hoverEnabled: true
                                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.SizeAllCursor
                                        drag.target: textOverlaySelection
                                        drag.minimumX: 0
                                        drag.maximumX: Math.max(0, pageSurface.width - textOverlaySelection.width)
                                        drag.minimumY: 0
                                        drag.maximumY: Math.max(0, pageSurface.height - textOverlaySelection.height)
                                        onPressed: {
                                            selectedAnnotationPage = pageDelegate.index
                                            selectedAnnotationId = modelData.id
                                            selectedAnnotationData = pdfDocument.textAnnotation(pageDelegate.index, modelData.id)
                                            selectedFormPage = -1
                                            selectedFormId = ""
                                            clearTextSelection()
                                            pdfDocument.currentPage = pageDelegate.index
                                        }
                                        onDoubleClicked: {
                                            editTextDlg.page = pageDelegate.index
                                            editTextDlg.annotationId = modelData.id
                                            editTextDlg.open()
                                        }
                                        onReleased: {
                                            pdfDocument.moveTextAnnotation(pageDelegate.index, modelData.id,
                                                                           textOverlaySelection.x / Math.max(1, pageSurface.width),
                                                                           textOverlaySelection.y / Math.max(1, pageSurface.height))
                                            selectedAnnotationData = pdfDocument.textAnnotation(pageDelegate.index, modelData.id)
                                        }
                                    }

                                    Rectangle {
                                        id: textResizeHandle
                                        z: 8
                                        visible: selectedAnnotationPage === pageDelegate.index && selectedAnnotationId === modelData.id
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        width: 12; height: 12; radius: 6
                                        color: accentViolet
                                        border.color: "white"
                                        border.width: 2
                                        ToolTip.visible: resizeHover.hovered
                                        ToolTip.text: tx("action.drag_to_resize_text")
                                        HoverHandler { id: resizeHover }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.SizeFDiagCursor
                                            property real startMouseX: 0
                                            property int startFontSize: 18
                                            onPressed: function(mouse) {
                                                startMouseX = mouse.x
                                                startFontSize = modelData.fontSize
                                            }
                                            onReleased: function(mouse) {
                                                var delta = mouse.x - startMouseX
                                                var nextSize = Math.max(8, Math.min(144, startFontSize + Math.round(delta / 2)))
                                                pdfDocument.resizeTextAnnotation(pageDelegate.index, modelData.id, nextSize)
                                                selectedAnnotationData = pdfDocument.textAnnotation(pageDelegate.index, modelData.id)
                                            }
                                        }
                                    }
                                }
                            }

                            Repeater {
                                model: {
                                    var revisionDependency = pdfDocument.pages.modelRevision
                                    return pdfDocument.formAnnotations(index)
                                }
                                delegate: Rectangle {
                                    id: formHitBox
                                    required property var modelData
                                    z: 31
                                    x: modelData.x * pageSurface.width
                                    y: modelData.y * pageSurface.height
                                    width: Math.max(16, modelData.w * pageSurface.width)
                                    height: Math.max(16, modelData.h * pageSurface.height)
                                    radius: 4
                                    color: "transparent"
                                    border.width: (tool === "formFill" || (selectedFormPage === pageDelegate.index && selectedFormId === modelData.id)) ? 2 : 0
                                    border.color: selectedFormPage === pageDelegate.index && selectedFormId === modelData.id ? accentViolet : accentCyan
                                    visible: tool === "select" || tool === "formFill" || tool === "formText" || tool === "formCheckbox" || tool === "formRadio" || tool === "formDropdown"
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            selectedFormPage = pageDelegate.index
                                            selectedFormId = modelData.id
                                            selectedFormData = pdfDocument.formAnnotation(pageDelegate.index, modelData.id)
                                            selectedAnnotationPage = -1
                                            selectedAnnotationId = ""
                                            clearTextSelection()
                                            if (tool === "formFill") {
                                                if (modelData.type === "checkbox" || modelData.type === "radio") {
                                                    var nextChecked = modelData.type === "radio" ? true : !modelData.checked
                                                    pdfDocument.updateFormField(pageDelegate.index, modelData.id, modelData.value || "", nextChecked, modelData.selectedIndex || 0)
                                                    selectedFormData = pdfDocument.formAnnotation(pageDelegate.index, modelData.id)
                                                } else {
                                                    formValueDlg.page = pageDelegate.index
                                                    formValueDlg.formId = modelData.id
                                                    formValueDlg.open()
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Canvas {
                                id: liveInk
                                anchors.fill: parent
                                visible: pageDelegate.drawingInk && (tool === "draw" || tool === "highlightPen")
                                renderStrategy: Canvas.Threaded
                                onPaint: {
                                    var ctx = getContext("2d")
                                    if (pageDelegate.clearInkCanvas) {
                                        ctx.clearRect(0, 0, width, height)
                                        pageDelegate.clearInkCanvas = false
                                        pageDelegate.paintedInkPoints = 0
                                    }
                                    var pts = pageDelegate.localInkPoints
                                    if (pts.length < 4)
                                        return
                                    var start = Math.max(0, pageDelegate.paintedInkPoints - 2)
                                    if (start + 3 >= pts.length)
                                        return
                                    ctx.beginPath()
                                    ctx.strokeStyle = tool === "highlightPen" ? highlightColor.toString() : drawColor.toString()
                                    ctx.globalAlpha = (tool === "highlightPen" ? highlightOpacity : drawOpacity) / 100.0
                                    ctx.lineWidth = tool === "highlightPen" ? highlightPenWidth : drawWidth
                                    ctx.lineCap = "round"
                                    ctx.lineJoin = "round"
                                    ctx.moveTo(pts[start] * width, pts[start + 1] * height)
                                    for (var i = start + 2; i + 1 < pts.length; i += 2)
                                        ctx.lineTo(pts[i] * width, pts[i + 1] * height)
                                    ctx.stroke()
                                    pageDelegate.paintedInkPoints = pts.length
                                }
                            }

                            Rectangle {
                                id: dragPreview
                                z: 15
                                visible: interactionArea.pressed && (tool === "select" || tool === "highlight" || tool === "redact" || tool === "crop")
                                x: Math.min(pageDelegate.pressX, interactionArea.mouseX)
                                y: Math.min(pageDelegate.pressY, interactionArea.mouseY)
                                width: Math.abs(interactionArea.mouseX - pageDelegate.pressX)
                                height: Math.abs(interactionArea.mouseY - pageDelegate.pressY)
                                color: tool === "redact" ? "#33dc2626" : tool === "crop" ? "#22059669" : tool === "highlight" ? "#33f59e0b" : "#263b82f6"
                                border.width: 2
                                border.color: tool === "redact" ? redactToolColor : tool === "crop" ? cropToolColor : (tool === "highlight" || tool === "highlightPen") ? highlightToolColor : pointerColor
                            }

                            Rectangle {
                                id: pendingOverlay
                                z: 30
                                visible: pendingActionPage === index
                                x: pendingActionRect.x * pageSurface.width
                                y: pendingActionRect.y * pageSurface.height
                                width: pendingActionRect.w * pageSurface.width
                                height: pendingActionRect.h * pageSurface.height
                                color: pendingActionTool === "redact" ? "#44dc2626" : "#22059669"
                                border.width: 2
                                border.color: pendingActionTool === "redact" ? redactToolColor : cropToolColor

                                Repeater {
                                    model: pendingActionTool === "crop" ? 4 : 0
                                    delegate: Rectangle {
                                        required property int index
                                        width: 12
                                        height: 12
                                        radius: 6
                                        color: "white"
                                        border.color: cropToolColor
                                        border.width: 2
                                        x: (index === 0 || index === 2) ? -width / 2 : pendingOverlay.width - width / 2
                                        y: (index === 0 || index === 1) ? -height / 2 : pendingOverlay.height - height / 2
                                        MouseArea {
                                            anchors.fill: parent
                                            preventStealing: true
                                            cursorShape: Qt.SizeFDiagCursor
                                            onPositionChanged: function(mouse) {
                                                if (!pressed)
                                                    return
                                                var p = parent.mapToItem(pageSurface, mouse.x, mouse.y)
                                                var nx = Math.max(0, Math.min(1, p.x / Math.max(1, pageSurface.width)))
                                                var ny = Math.max(0, Math.min(1, p.y / Math.max(1, pageSurface.height)))
                                                var r = pendingActionRect
                                                var x2 = r.x + r.w
                                                var y2 = r.y + r.h
                                                if (index === 0) pendingActionRect = ({"x": Math.min(nx, x2 - 0.03), "y": Math.min(ny, y2 - 0.03), "w": Math.max(0.03, x2 - nx), "h": Math.max(0.03, y2 - ny)})
                                                else if (index === 1) pendingActionRect = ({"x": r.x, "y": Math.min(ny, y2 - 0.03), "w": Math.max(0.03, nx - r.x), "h": Math.max(0.03, y2 - ny)})
                                                else if (index === 2) pendingActionRect = ({"x": Math.min(nx, x2 - 0.03), "y": r.y, "w": Math.max(0.03, x2 - nx), "h": Math.max(0.03, ny - r.y)})
                                                else pendingActionRect = ({"x": r.x, "y": r.y, "w": Math.max(0.03, nx - r.x), "h": Math.max(0.03, ny - r.y)})
                                            }
                                        }
                                    }
                                }
                            }

                            MouseArea {
                                id: interactionArea
                                z: 20
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton
                                enabled: pendingActionPage < 0 && (tool === "select" || tool === "hand" || !pdfDocument.locked) && !(Qt.platform.os === "android" && tool === "select")
                                hoverEnabled: true
                                preventStealing: true
                                cursorShape: tool === "hand" ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                                           : tool === "text" ? Qt.IBeamCursor
                                           : tool === "draw" || tool === "highlightPen" || tool === "redact" || tool === "crop" || tool === "highlight" || tool === "formText" || tool === "formCheckbox" || tool === "formRadio" || tool === "formDropdown" ? Qt.CrossCursor
                                           : tool === "formFill" ? Qt.PointingHandCursor : Qt.IBeamCursor

                                onPressed: function(mouse) {
                                    // Mark the page active without asking ListView to reposition.
                                    // This prevents the old Pointer-click jump.
                                    pdfDocument.currentPage = index
                                    pageDelegate.pressX = mouse.x
                                    pageDelegate.pressY = mouse.y
                                    if (tool === "select")
                                        clearOverlaySelection()
                                    if (tool === "formText" || tool === "formCheckbox" || tool === "formRadio" || tool === "formDropdown") {
                                        var formType = tool === "formText" ? "text" : tool === "formCheckbox" ? "checkbox" : tool === "formRadio" ? "radio" : "dropdown"
                                        var fw = (formType === "checkbox" || formType === "radio") ? 0.045 : 0.28
                                        var fh = (formType === "checkbox" || formType === "radio") ? 0.045 : 0.05
                                        var createdFormId = pdfDocument.addFormField(index, formType,
                                                                                    mouse.x / Math.max(1, width),
                                                                                    mouse.y / Math.max(1, height), fw, fh)
                                        if (createdFormId !== "") {
                                            selectedFormPage = index
                                            selectedFormId = createdFormId
                                            selectedFormData = pdfDocument.formAnnotation(index, createdFormId)
                                            tool = "formFill"
                                        }
                                        return
                                    }
                                    if (tool === "hand") {
                                        pageDelegate.handStartContentX = documentView.contentX
                                        pageDelegate.handStartContentY = documentView.contentY
                                    } else if (tool === "text") {
                                        textDlg.nx = mouse.x / Math.max(1, width)
                                        textDlg.ny = mouse.y / Math.max(1, height)
                                        textDlg.open()
                                    } else if (tool === "draw" || tool === "highlightPen") {
                                        pageDelegate.localInkPoints = [mouse.x / Math.max(1, width), mouse.y / Math.max(1, height)]
                                        pageDelegate.paintedInkPoints = 0
                                        pageDelegate.clearInkCanvas = true
                                        pageDelegate.drawingInk = true
                                        liveInk.requestPaint()
                                    }
                                }

                                onPositionChanged: function(mouse) {
                                    if (pressed && tool === "hand") {
                                        var dxPan = mouse.x - pageDelegate.pressX
                                        var dyPan = mouse.y - pageDelegate.pressY
                                        var maxX = Math.max(0, documentView.contentWidth - documentView.width)
                                        var maxY = Math.max(0, documentView.contentHeight - documentView.height)
                                        documentView.contentX = Math.max(0, Math.min(maxX, pageDelegate.handStartContentX - dxPan))
                                        documentView.contentY = Math.max(0, Math.min(maxY, pageDelegate.handStartContentY - dyPan))
                                    } else if (pressed && (tool === "draw" || tool === "highlightPen") && pageDelegate.drawingInk) {
                                        var pts = pageDelegate.localInkPoints
                                        var nx = mouse.x / Math.max(1, width)
                                        var ny = mouse.y / Math.max(1, height)
                                        var count = pts.length
                                        var lx = count >= 2 ? pts[count - 2] * width : mouse.x
                                        var ly = count >= 2 ? pts[count - 1] * height : mouse.y
                                        var dx = mouse.x - lx
                                        var dy = mouse.y - ly
                                        if ((dx * dx + dy * dy) >= (minInkStepPx * minInkStepPx)) {
                                            pts.push(nx)
                                            pts.push(ny)
                                            liveInk.requestPaint()
                                        }
                                    }
                                }

                                onReleased: function(mouse) {
                                    if (tool === "hand") {
                                        return
                                    } else if (tool === "draw" || tool === "highlightPen") {
                                        if (pageDelegate.localInkPoints.length >= 4) {
                                            if (tool === "highlightPen")
                                                pdfDocument.addHighlightInkStyled(index, pageDelegate.localInkPoints, highlightColor.toString(), Math.max(0.0015, highlightPenWidth / Math.max(1, pageSurface.width)), highlightOpacity)
                                            else
                                                pdfDocument.addInkStyled(index, pageDelegate.localInkPoints, drawColor.toString(), Math.max(0.0006, drawWidth / Math.max(1, pageSurface.width)), drawOpacity)
                                        }
                                        pageDelegate.localInkPoints = []
                                        pageDelegate.drawingInk = false
                                        pageDelegate.paintedInkPoints = 0
                                        pageDelegate.clearInkCanvas = true
                                        liveInk.requestPaint()
                                    } else if (tool === "select") {
                                        pageDelegate.finishTextDrag(mouse, false)
                                    } else if (tool === "highlight") {
                                        pageDelegate.finishTextDrag(mouse, true)
                                    } else if (tool === "redact" || tool === "crop") {
                                        var r = pageDelegate.normalizedRect(pageDelegate.pressX, pageDelegate.pressY, mouse.x, mouse.y)
                                        if (r.w >= 0.01 && r.h >= 0.01) {
                                            pendingActionPage = index
                                            pendingActionTool = tool
                                            pendingActionRect = r
                                        }
                                    }
                                }

                                onWheel: function(wheel) {
                                    if ((wheel.modifiers & Qt.ControlModifier) !== 0) {
                                        if (wheel.angleDelta.y > 0 || wheel.pixelDelta.y > 0)
                                            zoomIn()
                                        else
                                            zoomOut()
                                        wheel.accepted = true
                                        return
                                    }
                                    var delta = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y / 2
                                    var maxY = Math.max(0, documentView.contentHeight - documentView.height)
                                    documentView.contentY = Math.max(0, Math.min(maxY, documentView.contentY - delta))
                                    wheel.accepted = true
                                }

                                onCanceled: {
                                    pageDelegate.localInkPoints = []
                                    pageDelegate.drawingInk = false
                                    pageDelegate.paintedInkPoints = 0
                                    pageDelegate.clearInkCanvas = true
                                    liveInk.requestPaint()
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.margins: 8
                                width: pageBadge.implicitWidth + 14
                                height: 24
                                radius: 12
                                color: index === pdfDocument.currentPage ? accentColor : "#990f172a"
                                Label { id: pageBadge; anchors.centerIn: parent; text: i18n.number(index + 1); color: "white"; font.pixelSize: 10; font.bold: true }
                            }
                        }
                    }

                    footer: Item { width: documentView.width; height: 30 }
                }

                Rectangle {
                    id: pageNavigation
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    visible: !pdfFullScreenMode
                    height: visible ? navigationControls.implicitHeight + 8 : 0
                    color: panelColor
                    border.color: borderColor

                    RowLayout {
                        id: navigationControls
                        anchors.centerIn: parent
                        LayoutMirroring.enabled: false

                        ToolButton {
                            text: "←"
                            enabled: pdfDocument.currentPage > 0
                            Accessible.name: tx("action.previous_page")
                            ToolTip.visible: hovered
                            ToolTip.text: Accessible.name
                            onClicked: navigateToPage(pdfDocument.currentPage - 1)
                        }
                        TextField {
                            id: pageNumber
                            Layout.preferredWidth: Math.max(64, metrics.advanceWidth + 24)
                            horizontalAlignment: TextInput.AlignHCenter
                            selectByMouse: true
                            inputMethodHints: Qt.ImhDigitsOnly
                            Accessible.name: tx("dialog.page_number")
                            validator: IntValidator {
                                bottom: 1
                                top: Math.max(1, pdfDocument.pageCount)
                                locale: i18n.rtl ? "ar" : "en"
                            }
                            TextMetrics {
                                id: metrics
                                font: pageNumber.font
                                text: i18n.number(pdfDocument.pageCount)
                            }
                            Binding on text {
                                when: !pageNumber.activeFocus
                                value: i18n.number(pdfDocument.currentPage + 1)
                                restoreMode: Binding.RestoreNone
                            }
                            onActiveFocusChanged: if (activeFocus) selectAll()
                            onAccepted: {
                                var page = Number.fromLocaleString(Qt.locale(validator.locale), text)
                                navigateToPage(page - 1)
                                documentView.forceActiveFocus()
                            }
                            Keys.onEscapePressed: documentView.forceActiveFocus()
                        }
                        Label {
                            text: "/ " + i18n.number(pdfDocument.pageCount)
                            color: mutedColor
                        }
                        ToolButton {
                            text: "→"
                            enabled: pdfDocument.currentPage + 1 < pdfDocument.pageCount
                            Accessible.name: tx("action.next_page")
                            ToolTip.visible: hovered
                            ToolTip.text: Accessible.name
                            onClicked: navigateToPage(pdfDocument.currentPage + 1)
                        }
                    }
                }
            }

            Rectangle {
                visible: !pdfFullScreenMode
                SplitView.preferredWidth: visible ? 285 : 0
                SplitView.minimumWidth: visible ? 225 : 0
                color: panelColor
                gradient: Gradient {
                    GradientStop { position: 0.0; color: appSettings.darkMode ? "#20263a" : "#fffaff" }
                    GradientStop { position: 1.0; color: appSettings.darkMode ? "#172b2c" : "#f7fffc" }
                }
                border.color: borderColor
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 9
                    Label { text: tx("section.document"); font.bold: true; color: mutedColor }
                    Label { text: displayDocumentTitle(); Layout.fillWidth: true; elide: Text.ElideMiddle; font.pixelSize: 15; color: textColor }
                    Label { text: tx("label.pages", [i18n.number(pdfDocument.pageCount)]); color: mutedColor }
                    Rectangle { Layout.fillWidth: true; height: 1; color: borderColor }
                    Label { text: tx("section.quick_actions"); font.bold: true; color: mutedColor }
                    Button { text: tx("action.insert_image"); Layout.fillWidth: true; onClicked: imageDlg.open() }
                    Button { text: tx("action.signature"); Layout.fillWidth: true; onClicked: signatureDlg.open() }
                    Button { text: tx("action.add_watermark"); Layout.fillWidth: true; onClicked: waterDlg.open() }
                    Button { text: tx("action.add_page_numbers"); Layout.fillWidth: true; onClicked: pdfDocument.addPageNumbers() }
                    Button { text: tx("action.bates"); Layout.fillWidth: true; onClicked: batesDlg.open() }
                    Button { text: tx("action.combine_another"); Layout.fillWidth: true; onClicked: appendDlg.open() }
                    Rectangle { Layout.fillWidth: true; height: 1; color: borderColor }
                    Label { text: tx("section.security"); font.bold: true; color: mutedColor }
                    Switch { text: tx("action.lock_now"); checked: pdfDocument.locked; onToggled: pdfDocument.setLocked(checked) }
                    Button { text: tx("action.redact"); Layout.fillWidth: true; onClicked: chooseTool("redact") }
                    Button { text: tx("action.password_permissions"); enabled: providersState.qpdf; Layout.fillWidth: true; onClicked: securityDlg.open() }
                    Label { text: tx("security.explanation"); wrapMode: Text.WordWrap; Layout.fillWidth: true; color: mutedColor; font.pixelSize: 11 }
                    Item { Layout.fillHeight: true }
                    Button { text: tx("action.save_as_pdf"); Layout.fillWidth: true; highlighted: true; onClicked: saveDlg.open() }
                }
            }
        }
    }
}
