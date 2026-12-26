#!/usr/bin/env python3
"""Zgłoszenia problemów z Kmessaging w okienku.

  tools/report-viewer.py [plik zgłoszenia]    otwiera okno
  tools/report-viewer.py --menu               dodaje je do menu programów

Po lewej zgłoszenia z prywatnego repozytorium (przez gh), po prawej treść.
Odszyfrowuje tools/open-report.sh Twoim kluczem (packaging/report-key.sh).
Odszyfrowana treść nie trafia na dysk, chyba że wybierzesz „Zapisz”.
Potrzebuje PySide6 (Arch: pyside6).
"""
import json
import os
import re
import sys

from PySide6.QtCore import QDateTime, QLocale, QProcess, QSettings, Qt, QUrl
from PySide6.QtGui import QAction, QColor, QDesktopServices, QFontDatabase, QIcon, QKeySequence, QSyntaxHighlighter, QTextCursor
from PySide6.QtWidgets import (QApplication, QCheckBox, QFileDialog, QHBoxLayout, QLabel, QLineEdit, QListWidget,
                               QListWidgetItem, QMainWindow, QMessageBox, QPlainTextEdit, QSplitter, QStyle,
                               QTabWidget, QVBoxLayout, QWidget)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OPEN = os.path.join(ROOT, "tools", "open-report.sh")
REPO = os.environ.get("KMESSAGING_REPORTS_REPO", "DamianKantorski/kmessaging-reports")
ICON = os.path.join(ROOT, "packaging", "io.github.damiankantorski.kmessaging.svg")
# every report with when it came, from the issues the repository's workflow
# makes; the files themselves say which there are
FILES = ["api", f"repos/{REPO}/git/trees/HEAD?recursive=1", "-q",
         '[.tree[].path | select(startswith("reports/") and endswith(".cms"))]']
ISSUES = ["issue", "list", "-R", REPO, "--state", "all", "--limit", "1000", "--json", "title,createdAt,url,state"]
LEVEL = re.compile(r"^[\d-]+ [\d:.]+ (DBG|INF|WRN|ERR|FTL)\b")


def sections(text):
    """[(name, content)] of a report: "== name ==" lines begin the parts"""
    parts, name, lines = [], None, []
    for line in text.split("\n"):
        # (only the app's own headings: a log can hold a line like that)
        m = re.fullmatch(r"== (Description|System|[\w.-]+\.log(?:\.1)?) ==", line)
        if m:
            if name is not None:
                parts.append((name, "\n".join(lines).strip("\n")))
            name, lines = m[1], []
        else:
            lines.append(line)
    if name is not None:
        parts.append((name, "\n".join(lines).strip("\n")))
    return parts


class Colours(QSyntaxHighlighter):
    """errors in red, warnings in orange"""

    def __init__(self, document, dark):
        super().__init__(document)
        red, orange = ("#ff6b6b", "#ffb454") if dark else ("#c62828", "#a15c00")
        self.of = {"ERR": QColor(red), "FTL": QColor(red), "WRN": QColor(orange)}

    def highlightBlock(self, text):
        m = LEVEL.match(text)
        if m and m[1] in self.of:
            self.setFormat(0, len(text), self.of[m[1]])


class Log(QWidget):
    """a log, with only its warnings and errors when asked"""

    def __init__(self, text):
        super().__init__()
        self.lines = text.split("\n")
        self.only = QCheckBox("Tylko ostrzeżenia i błędy")
        self.view = QPlainTextEdit(readOnly=True, lineWrapMode=QPlainTextEdit.LineWrapMode.NoWrap)
        self.view.setFont(QFontDatabase.systemFont(QFontDatabase.SystemFont.FixedFont))
        self.colours = Colours(self.view.document(), self.palette().base().color().lightness() < 128)
        errors = sum(bool(re.search(r"^\S+ \S+ (ERR|FTL)\b", l)) for l in self.lines)
        box = QVBoxLayout(self)
        row = QHBoxLayout()
        row.addWidget(self.only)
        row.addStretch()
        row.addWidget(QLabel(f"{len(self.lines)} linii, błędów: {errors}"))
        box.addLayout(row)
        box.addWidget(self.view)
        self.only.toggled.connect(self.fill)
        self.fill()

    def fill(self):
        lines, keep = self.lines, False
        if self.only.isChecked():
            lines = []
            for line in self.lines:
                m = LEVEL.match(line)
                if m:
                    keep = m[1] in ("WRN", "ERR", "FTL")
                if keep:  # (with the lines that go on from it)
                    lines.append(line)
        self.view.setPlainText("\n".join(lines))


class Window(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("Zgłoszenia Kmessaging")
        self.setWindowIcon(QIcon(ICON))
        self.resize(1150, 720)
        self.text, self.name, self.running = "", "", []
        self.seen = QSettings("kmessaging", "report-viewer")

        style, bar = self.style(), self.addToolBar("Główny")
        bar.setMovable(False)
        bar.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextBesideIcon)

        def action(text, icon, fallback, key, slot):
            a = QAction(QIcon.fromTheme(icon, style.standardIcon(fallback)), text, self)
            a.setShortcut(key)
            a.triggered.connect(slot)
            bar.addAction(a)
            return a

        P, K = QStyle.StandardPixmap, QKeySequence.StandardKey
        action("Odśwież", "view-refresh", P.SP_BrowserReload, K.Refresh, self.refresh)
        action("Otwórz plik…", "document-open", P.SP_DialogOpenButton, K.Open, self.pick)
        self.save_action = action("Zapisz jako tekst…", "document-save-as", P.SP_DialogSaveButton, K.Save, self.save)
        self.web_action = action("Na GitHubie", "internet-web-browser", P.SP_FileLinkIcon, "", self.web)
        self.save_action.setEnabled(False)
        self.web_action.setEnabled(False)

        self.list = QListWidget()
        self.list.currentItemChanged.connect(self.chosen)
        self.search = QLineEdit(placeholderText="Szukaj w tej karcie (Enter: następne)", clearButtonEnabled=True)
        self.search.returnPressed.connect(self.find)
        find = QAction(self)
        find.setShortcut(K.Find)
        find.triggered.connect(lambda: (self.search.setFocus(), self.search.selectAll()))
        self.addAction(find)
        self.tabs = QTabWidget()
        right = QWidget()
        box = QVBoxLayout(right)
        box.setContentsMargins(0, 0, 0, 0)
        box.addWidget(self.search)
        box.addWidget(self.tabs)
        split = QSplitter()
        split.addWidget(self.list)
        split.addWidget(right)
        split.setSizes([270, 880])
        split.setStretchFactor(1, 1)
        self.setCentralWidget(split)
        self.setAcceptDrops(True)
        self.note("Wybierz zgłoszenie z listy albo upuść tu plik z e-maila lub GitHuba.")

    # --- programs, without stopping the window

    def run(self, program, args, done):
        """done(output, error); the error is empty when it went well"""
        p = QProcess(self)
        self.running.append(p)

        def finished():
            if p not in self.running:
                return
            self.running.remove(p)
            out = bytes(p.readAllStandardOutput()).decode("utf-8", "replace")
            err = bytes(p.readAllStandardError()).decode("utf-8", "replace").strip()
            if p.error() == QProcess.ProcessError.FailedToStart:
                err = f"Nie ma programu {program}."
            elif p.exitCode() == 0 and p.exitStatus() == QProcess.ExitStatus.NormalExit:
                err = ""
            else:
                err = err or f"{program}: kod {p.exitCode()}"
            p.deleteLater()
            done(out, err)

        p.finished.connect(finished)
        p.errorOccurred.connect(lambda e: finished() if e == QProcess.ProcessError.FailedToStart else None)
        p.start(program, args)

    # --- the list

    def refresh(self):
        self.statusBar().showMessage("Pobieram listę…")
        self.run("gh", FILES, self.on_files)

    def on_files(self, out, err):
        if err:
            self.statusBar().showMessage("Nie udało się pobrać listy: " + err.splitlines()[0])
            return
        ids = [os.path.basename(p)[:-4] for p in json.loads(out)]
        self.run("gh", ISSUES, lambda o, e: self.on_issues(ids, json.loads(o) if not e else []))

    def on_issues(self, ids, issues):
        about = {i["title"].removeprefix("Report "): i for i in issues}
        current = self.list.currentItem()
        current = current.data(Qt.ItemDataRole.UserRole) if current else None
        self.list.blockSignals(True)
        self.list.clear()
        for id in sorted(ids, key=lambda i: (about.get(i, {}).get("createdAt", i[:4] + "-" + i[4:6] + "-" + i[6:8]), i), reverse=True):
            issue = about.get(id, {})
            when = QDateTime.fromString(issue.get("createdAt", ""), Qt.DateFormat.ISODate).toLocalTime()
            day = when.toString("d.MM.yyyy, HH:mm") if when.isValid() else f"{id[6:8]}.{id[4:6]}.{id[:4]}"
            item = QListWidgetItem(f"{day}\n{id}" + ("  (zamknięte)" if issue.get("state") == "CLOSED" else ""))
            item.setData(Qt.ItemDataRole.UserRole, id)
            item.setData(Qt.ItemDataRole.UserRole + 1, issue.get("url", ""))
            self.bold(item, not self.seen.contains(id))
            self.list.addItem(item)
            if id == current:
                self.list.setCurrentItem(item)
        self.list.blockSignals(False)
        self.statusBar().showMessage(f"Zgłoszeń: {len(ids)}")

    @staticmethod
    def bold(item, on):
        font = item.font()
        font.setBold(on)
        item.setFont(font)

    def chosen(self, item):
        if item:
            self.web_action.setEnabled(bool(item.data(Qt.ItemDataRole.UserRole + 1)))
            self.open(item.data(Qt.ItemDataRole.UserRole), item)

    # --- one report

    def open(self, what, item=None):
        self.name, self.text = os.path.basename(what), ""
        self.save_action.setEnabled(False)
        self.note("Otwieram…")

        def done(out, err):
            if self.name != os.path.basename(what):
                return  # another one was chosen meanwhile
            if err:
                self.note("Nie udało się otworzyć zgłoszenia.\n\n" + err
                          + "\n\nMoże być zaszyfrowane innym kluczem albo plik jest uszkodzony.")
                return
            if item:
                self.seen.setValue(what, True)
                self.bold(item, False)
            self.show_report(out)

        self.run(OPEN, [what], done)

    def note(self, text):
        self.tabs.clear()
        label = QLabel(text, alignment=Qt.AlignmentFlag.AlignCenter, wordWrap=True)
        label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        label.setTextFormat(Qt.TextFormat.PlainText)
        self.tabs.addTab(label, "Zgłoszenie")

    def show_report(self, text):
        self.text = text
        self.save_action.setEnabled(True)
        self.setWindowTitle(f"{self.name} – Zgłoszenia Kmessaging")
        parts = sections(text) or [("Description", text)]
        self.tabs.clear()
        first = QPlainTextEdit(readOnly=True)
        first.setPlainText("\n\n".join(("" if n == "Description" else "— System —\n") + t
                                       for n, t in parts if n in ("Description", "System")))
        self.tabs.addTab(first, "Opis i system")
        names = {"daemon.log": "Mostek", "daemon.log.1": "Mostek, starsze"}
        for name, content in parts:
            if name not in ("Description", "System"):
                self.tabs.addTab(Log(content), names.get(name, "Aplikacja, starsze" if name.endswith(".1") else "Aplikacja"))

    def find(self):
        page = self.tabs.currentWidget()
        view = page.view if isinstance(page, Log) else page
        if not isinstance(view, QPlainTextEdit) or not self.search.text():
            return
        if not view.find(self.search.text()):
            view.moveCursor(QTextCursor.MoveOperation.Start)
            if not view.find(self.search.text()):
                self.statusBar().showMessage(f"Nie ma tu „{self.search.text()}”", 4000)

    def pick(self):
        path, _ = QFileDialog.getOpenFileName(self, "Otwórz zgłoszenie", "", "Zgłoszenia (*.txt *.cms);;Wszystkie pliki (*)")
        if path:
            self.open_file(path)

    def open_file(self, path):
        self.list.setCurrentItem(None)
        self.web_action.setEnabled(False)
        self.open(path)

    def save(self):
        path, _ = QFileDialog.getSaveFileName(self, "Zapisz odszyfrowane zgłoszenie", os.path.splitext(self.name)[0] + "-odczytane.txt", "Tekst (*.txt)")
        if not path:
            return
        try:
            with open(path, "w", encoding="utf-8", opener=lambda p, f: os.open(p, f, 0o600)) as f:
                f.write(self.text)
        except OSError as e:
            QMessageBox.warning(self, "Zapis się nie udał", str(e))

    def web(self):
        item = self.list.currentItem()
        if item:
            QDesktopServices.openUrl(QUrl(item.data(Qt.ItemDataRole.UserRole + 1)))

    def dragEnterEvent(self, e):
        if e.mimeData().hasUrls() and e.mimeData().urls()[0].isLocalFile():
            e.acceptProposedAction()

    def dropEvent(self, e):
        self.open_file(e.mimeData().urls()[0].toLocalFile())


def add_to_menu():
    folder = os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share"), "applications")
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "kmessaging-report-viewer.desktop")
    with open(path, "w", encoding="utf-8") as f:
        f.write("[Desktop Entry]\nType=Application\nName=Zgłoszenia Kmessaging\n"
                f'Exec=python3 "{os.path.abspath(__file__)}" %f\nIcon={ICON}\nCategories=Development;\n')
    print("Dodano do menu:", path)


def main():
    if sys.argv[1:] == ["--menu"]:
        return add_to_menu()
    app = QApplication(sys.argv)
    app.setApplicationName("kmessaging-report-viewer")
    app.setDesktopFileName("kmessaging-report-viewer")
    QLocale.setDefault(QLocale(QLocale.Language.Polish))
    window = Window()
    window.show()
    window.refresh()
    if len(app.arguments()) > 1:
        window.open_file(app.arguments()[1])
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
