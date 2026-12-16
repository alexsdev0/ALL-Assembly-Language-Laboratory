#!/usr/bin/env python3
"""ALL Studio 2.0: IDE grafico per la toolchain assembly x86-64 ALL."""

from __future__ import annotations

import argparse
import os
import queue
import re
import shutil
import subprocess
import threading
import time
from pathlib import Path
import tkinter as tk
from tkinter import filedialog, font as tkfont, messagebox, simpledialog, ttk

APP_VERSION = "2.0.0"
DEFAULT_SIZE = 12

# ── Palette ──────────────────────────────────────────────────────────────
BG = "#0d1016"
PANEL = "#141922"
PANEL_ALT = "#1a202b"
PANEL_HOVER = "#242c3a"
BORDER = "#262e3b"
TEXT = "#e6ebf3"
MUTED = "#8593a8"
DIM = "#556174"
ACCENT = "#5b9dff"
ACCENT_DARK = "#2f6fe0"
GREEN = "#5fd3a0"
RED = "#ff6b76"
YELLOW = "#f0c674"
EDITOR_BG = "#0f131a"
GUTTER_BG = "#0f131a"
CURRENT_LINE = "#151b26"
SELECT = "#243b5e"
STATUS_BG = "#0a0d12"
OUTPUT_BG = "#0b0e13"
SCROLL = "#2a3342"
SCROLL_HOVER = "#3a4659"

# ── Sintassi ─────────────────────────────────────────────────────────────
SYNTAX_COLORS = {
    "keyword": "#7db4ff",
    "register": "#c9a2f7",
    "label": "#7fdcb4",
    "directive": "#f0b97a",
    "comment": "#6b7a90",
    "number": "#f2a56f",
    "string": "#a5d99a",
}
_KEYWORDS = (
    "mov movzx movsx lea push pop add sub mul imul div idiv inc dec neg and or xor not "
    "shl shr sal sar rol ror cmp test jmp je jne jz jnz jg jge jl jle ja jae jb jbe js jns "
    "call ret leave syscall int nop hlt xchg cmove cmovne loop rep movsb stosb"
).split()
TOKEN_RE = re.compile("|".join([
    r"(?P<comment>;.*)",
    r"(?P<string>\"(?:[^\"\\]|\\.)*\"?|'(?:[^'\\]|\\.)*'?)",
    r"(?P<directive>(?<![\w.])\.[A-Za-z_]\w*|\b(?:section|segment|global|extern|db|dw|dd|dq|equ|times|resb|resw|resd|resq|align|bits|default)\b)",
    r"(?P<register>\b(?:[re]?(?:ax|bx|cx|dx|si|di|bp|sp)|r(?:8|9|1[0-5])[dwb]?|[abcd][lh]|[sd]il|[sb]pl|[xy]mm(?:\d|1[0-5]))\b)",
    r"(?P<keyword>\b(?:" + "|".join(_KEYWORDS) + r")\b)",
    r"(?P<number>(?<![\w.])-?(?:0[xX][0-9A-Fa-f]+|0[bB][01]+|[0-9][0-9A-Fa-f]*[hH]|\d+)\b)",
]), re.IGNORECASE)
LABEL_RE = re.compile(r"^\s*([A-Za-z_.$][\w.$]*:)")

TOOLS = (("all-tool", "Assembler"), ("all-ld", "Linker"), ("all-loader", "Loader"))


def _rounded_rect(canvas: tk.Canvas, x1, y1, x2, y2, r, **kw):
    pts = [x1 + r, y1, x2 - r, y1, x2, y1, x2, y1 + r, x2, y2 - r, x2, y2,
           x2 - r, y2, x1 + r, y2, x1, y2, x1, y2 - r, x1, y1 + r, x1, y1]
    return canvas.create_polygon(pts, smooth=True, **kw)


class FlatButton(tk.Label):
    """Pulsante piatto con effetto hover."""

    KINDS = {
        "ghost": ("#1a202b", "#242c3a", TEXT, "#2c3545"),
        "accent": (ACCENT_DARK, "#4181f3", "#ffffff", ACCENT_DARK),
        "success": ("#1d7a55", "#25936a", "#ffffff", "#1d7a55"),
        "icon": (PANEL, "#242c3a", MUTED, PANEL),
    }

    def __init__(self, master, text, command, kind="ghost", font=None, padx=14, pady=7, **kw):
        self._c_bg, self._c_hover, self._c_fg, border = self.KINDS[kind]
        super().__init__(master, text=text, bg=self._c_bg, fg=self._c_fg, font=font,
                         padx=padx, pady=pady, cursor="hand2", highlightthickness=1,
                         highlightbackground=border, highlightcolor=border, **kw)
        self._cmd = command
        self._enabled = True
        self.bind("<Enter>", lambda _e: self._enabled and self.configure(bg=self._c_hover))
        self.bind("<Leave>", lambda _e: self.configure(bg=self._c_bg if self._enabled else "#161b24"))
        self.bind("<ButtonPress-1>", lambda _e: self._enabled and self.configure(bg=ACCENT_DARK if self._c_bg != ACCENT_DARK else "#2459b8"))
        self.bind("<ButtonRelease-1>", self._release)

    def _release(self, e):
        if not self._enabled:
            return
        self.configure(bg=self._c_hover)
        if 0 <= e.x <= self.winfo_width() and 0 <= e.y <= self.winfo_height():
            self._cmd()

    def set_enabled(self, enabled: bool):
        self._enabled = enabled
        if enabled:
            self.configure(bg=self._c_bg, fg=self._c_fg, cursor="hand2")
        else:
            self.configure(bg="#161b24", fg="#4d596b", cursor="arrow")


class AllStudio:
    def __init__(self, root: tk.Tk, project_root: Path):
        self.root = root
        self.project_root = project_root.resolve()
        if os.access(self.project_root, os.W_OK):
            self.artifacts = self.project_root / "artifacts"
        else:
            data_home = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local" / "share"))
            self.artifacts = data_home / "all-studio" / "artifacts"
        self.artifacts.mkdir(parents=True, exist_ok=True)
        self.current_file: Path | None = None
        self.last_object: Path | None = None
        self.last_executable: Path | None = None
        self.dirty = False
        self.busy = False
        self.find_visible = False
        self.result_queue: queue.Queue = queue.Queue()
        self.highlight_job = None
        self.tree_items: dict[str, str] = {}
        self.tool_rows: dict[str, tuple[tk.Label, tk.Label]] = {}
        self.font_size = DEFAULT_SIZE
        self._pick_fonts()
        self._setup_window()
        self._setup_styles()
        self._build_menu()
        self._build_ui()
        self._bind_shortcuts()
        self.refresh_project_tree()
        self.new_file(show_welcome=False)
        self._refresh_tool_status()
        self.root.after(100, self._poll_results)
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    # ── Font e finestra ───────────────────────────────────────────────────
    def _pick_fonts(self):
        families = set(tkfont.families(self.root))

        def pick(candidates, fallback):
            for name in candidates:
                if name in families:
                    return name
            return fallback

        self.ui_family = pick(["Inter", "Segoe UI", "SF Pro Text", "Noto Sans", "Ubuntu", "Cantarell", "Helvetica Neue"], "DejaVu Sans")
        self.mono_family = pick(["JetBrains Mono", "Cascadia Code", "Fira Code", "Source Code Pro",
                                 "Consolas", "Menlo", "Ubuntu Mono", "Noto Sans Mono"], "DejaVu Sans Mono")
        kw = dict(root=self.root, family=self.mono_family)
        self.code_font = tkfont.Font(size=self.font_size, **kw)
        self.code_bold = tkfont.Font(size=self.font_size, weight="bold", **kw)
        self.code_italic = tkfont.Font(size=self.font_size, slant="italic", **kw)
        self.gutter_font = tkfont.Font(size=self.font_size - 1, **kw)
        self.out_font = tkfont.Font(size=10, **kw)
        self.f_ui = (self.ui_family, 10)
        self.f_ui_b = (self.ui_family, 10, "bold")
        self.f_small = (self.ui_family, 9)
        self.f_section = (self.ui_family, 8, "bold")

    def _setup_window(self):
        self.root.title(f"ALL Studio {APP_VERSION}")
        sw, sh = self.root.winfo_screenwidth(), self.root.winfo_screenheight()
        w, h = min(1360, sw - 80), min(860, sh - 100)
        x, y = max(0, (sw - w) // 2), max(0, (sh - h) // 2 - 20)
        self.root.geometry(f"{w}x{h}+{x}+{y}")
        self.root.minsize(940, 620)
        self.root.configure(bg=BG)

    def _setup_styles(self):
        style = ttk.Style(self.root)
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        # Treeview senza bordo
        style.layout("Treeview", [("Treeview.treearea", {"sticky": "nswe"})])
        style.configure("Treeview", background=PANEL, fieldbackground=PANEL, foreground=TEXT,
                        borderwidth=0, rowheight=28, indent=16, font=self.f_ui)
        style.map("Treeview", background=[("selected", SELECT)], foreground=[("selected", "#ffffff")])
        # Scrollbar sottili, senza frecce
        for orient, name in (("Vertical", "ns"), ("Horizontal", "ew")):
            sname = f"Studio.{orient}.TScrollbar"
            style.layout(sname, [(f"{orient}.Scrollbar.trough", {"sticky": name, "children": [
                (f"{orient}.Scrollbar.thumb", {"expand": "1", "sticky": "nswe"})]})])
            style.configure(sname, troughcolor=EDITOR_BG, background=SCROLL, bordercolor=EDITOR_BG,
                            lightcolor=SCROLL, darkcolor=SCROLL, arrowsize=11, gripcount=0, relief="flat")
            style.map(sname, background=[("active", SCROLL_HOVER), ("pressed", SCROLL_HOVER)],
                      lightcolor=[("active", SCROLL_HOVER)], darkcolor=[("active", SCROLL_HOVER)])
        style.configure("Studio.Horizontal.TProgressbar", troughcolor=PANEL_ALT, background=ACCENT,
                        bordercolor=STATUS_BG, lightcolor=ACCENT, darkcolor=ACCENT, thickness=4)

    # ── Menu ──────────────────────────────────────────────────────────────
    def _menu(self, parent):
        return tk.Menu(parent, tearoff=False, bg=PANEL, fg=TEXT, activebackground=SELECT,
                       activeforeground="#ffffff", relief="flat", bd=0, font=self.f_ui)

    def _build_menu(self):
        bar = self._menu(self.root)
        file_menu = self._menu(bar)
        file_menu.add_command(label="Nuovo", accelerator="Ctrl+N", command=self.new_file)
        file_menu.add_command(label="Apri…", accelerator="Ctrl+O", command=self.open_file)
        file_menu.add_command(label="Salva", accelerator="Ctrl+S", command=self.save_file)
        file_menu.add_command(label="Salva con nome…", command=self.save_file_as)
        file_menu.add_separator()
        file_menu.add_command(label="Esci", command=self.close)
        bar.add_cascade(label="File", menu=file_menu)

        edit_menu = self._menu(bar)
        edit_menu.add_command(label="Annulla", accelerator="Ctrl+Z", command=self.undo)
        edit_menu.add_command(label="Ripeti", accelerator="Ctrl+Y", command=self.redo)
        edit_menu.add_separator()
        edit_menu.add_command(label="Trova…", accelerator="Ctrl+F", command=self.show_find)
        edit_menu.add_command(label="Commenta / Decommenta", accelerator="Ctrl+/", command=self._toggle_comment)
        bar.add_cascade(label="Modifica", menu=edit_menu)

        view_menu = self._menu(bar)
        view_menu.add_command(label="Ingrandisci", accelerator="Ctrl++", command=lambda: self.zoom(1))
        view_menu.add_command(label="Riduci", accelerator="Ctrl+-", command=lambda: self.zoom(-1))
        view_menu.add_command(label="Dimensione predefinita", accelerator="Ctrl+0", command=self.zoom_reset)
        bar.add_cascade(label="Visualizza", menu=view_menu)

        build_menu = self._menu(bar)
        build_menu.add_command(label="Compila toolchain", command=self.build_toolchain)
        build_menu.add_command(label="Assembla file corrente", accelerator="F7", command=self.assemble_current)
        build_menu.add_command(label="Collega oggetti…", command=self.link_objects)
        build_menu.add_command(label="Esegui ultimo eseguibile", accelerator="F5", command=self.run_executable)
        bar.add_cascade(label="Build", menu=build_menu)

        help_menu = self._menu(bar)
        help_menu.add_command(label="Informazioni su ALL Studio", command=self.about)
        help_menu.add_command(label="Apri README", command=self.open_readme)
        bar.add_cascade(label="Aiuto", menu=help_menu)
        self.root.config(menu=bar)

    # ── Interfaccia ───────────────────────────────────────────────────────
    def _build_ui(self):
        self._build_header()
        self._build_statusbar()

        body = tk.Frame(self.root, bg=BG)
        body.pack(fill="both", expand=True, padx=16, pady=(0, 10))
        self.h_panes = tk.PanedWindow(body, orient="horizontal", bg=BG, bd=0, sashwidth=8,
                                      sashrelief="flat", opaqueresize=True)
        self.h_panes.pack(fill="both", expand=True)

        explorer = tk.Frame(self.h_panes, bg=PANEL, highlightbackground=BORDER, highlightthickness=1)
        self.v_panes = tk.PanedWindow(self.h_panes, orient="vertical", bg=BG, bd=0, sashwidth=8,
                                      sashrelief="flat", opaqueresize=True)
        self.h_panes.add(explorer, minsize=210, width=255)
        self.h_panes.add(self.v_panes, minsize=520, stretch="always")

        self._build_explorer(explorer)
        editor_area = tk.Frame(self.v_panes, bg=EDITOR_BG, highlightbackground=BORDER, highlightthickness=1)
        output_area = tk.Frame(self.v_panes, bg=OUTPUT_BG, highlightbackground=BORDER, highlightthickness=1)
        self.v_panes.add(editor_area, minsize=240, stretch="always")
        self.v_panes.add(output_area, minsize=110, height=210, stretch="never")
        self._build_editor(editor_area)
        self._build_output(output_area)

    def _build_header(self):
        header = tk.Frame(self.root, bg=BG)
        header.pack(fill="x", padx=16, pady=(14, 12))

        logo = tk.Canvas(header, width=40, height=40, bg=BG, highlightthickness=0)
        _rounded_rect(logo, 1, 1, 39, 39, 11, fill=ACCENT_DARK, outline="")
        _rounded_rect(logo, 1, 1, 39, 20, 11, fill="#3d7ff0", outline="")
        _rounded_rect(logo, 1, 12, 39, 39, 11, fill=ACCENT_DARK, outline="")
        logo.create_text(20, 20, text="A", fill="#ffffff", font=(self.mono_family, 18, "bold"))
        logo.pack(side="left")
        brand = tk.Frame(header, bg=BG)
        brand.pack(side="left", padx=(12, 0))
        title_row = tk.Frame(brand, bg=BG)
        title_row.pack(anchor="w")
        tk.Label(title_row, text="ALL Studio", bg=BG, fg=TEXT, font=(self.ui_family, 15, "bold")).pack(side="left")
        tk.Label(title_row, text=f"  v{APP_VERSION}", bg=BG, fg=DIM, font=self.f_small).pack(side="left", pady=(4, 0))
        tk.Label(brand, text="Assembly Language Laboratory", bg=BG, fg=MUTED, font=self.f_small).pack(anchor="w")

        actions = tk.Frame(header, bg=BG)
        actions.pack(side="right")
        self.build_button = FlatButton(actions, "⚙  Compila", self.build_toolchain, font=self.f_ui_b)
        self.assemble_button = FlatButton(actions, "⇧  Assembla", self.assemble_current, kind="accent", font=self.f_ui_b)
        self.link_button = FlatButton(actions, "⛓  Collega", self.link_objects, font=self.f_ui_b)
        self.run_button = FlatButton(actions, "▶  Esegui", self.run_executable, kind="success", font=self.f_ui_b)
        self.build_button.pack(side="left", padx=(0, 6))
        tk.Frame(actions, bg=BORDER, width=1, height=24).pack(side="left", padx=8)
        self.assemble_button.pack(side="left", padx=3)
        self.link_button.pack(side="left", padx=3)
        self.run_button.pack(side="left", padx=(3, 0))

        tk.Frame(self.root, bg=BORDER, height=1).pack(fill="x", padx=16, pady=(0, 12))

    def _build_statusbar(self):
        status = tk.Frame(self.root, bg=STATUS_BG, height=28)
        status.pack(side="bottom", fill="x")
        status.pack_propagate(False)
        self.status_var = tk.StringVar(value="Pronto")
        self.tools_var = tk.StringVar(value="Toolchain —")
        self.cursor_var = tk.StringVar(value="Ln 1, Col 1")
        self.status_dot = tk.Label(status, text="●", bg=STATUS_BG, fg=GREEN, font=(self.ui_family, 9))
        self.status_dot.pack(side="left", padx=(14, 6))
        tk.Label(status, textvariable=self.status_var, bg=STATUS_BG, fg=MUTED,
                 font=self.f_small).pack(side="left")
        self.progress = ttk.Progressbar(status, mode="indeterminate", length=90,
                                        style="Studio.Horizontal.TProgressbar")
        for text in ("UTF-8", "x86-64"):
            tk.Label(status, text=text, bg=STATUS_BG, fg=DIM, font=self.f_small).pack(side="right", padx=(0, 14))
        tk.Label(status, textvariable=self.tools_var, bg=STATUS_BG, fg=MUTED,
                 font=self.f_small).pack(side="right", padx=(0, 18))
        tk.Label(status, textvariable=self.cursor_var, bg=STATUS_BG, fg=MUTED,
                 font=self.f_small).pack(side="right", padx=(0, 18))

    def _build_explorer(self, explorer):
        head = tk.Frame(explorer, bg=PANEL)
        head.pack(fill="x", padx=12, pady=(12, 6))
        tk.Label(head, text="ESPLORA", bg=PANEL, fg=MUTED, font=self.f_section).pack(side="left")
        FlatButton(head, "↻", self.refresh_project_tree, kind="icon", font=self.f_ui, padx=7, pady=1).pack(side="right")
        tk.Label(explorer, text=f"◈  {self.project_root.name}", bg=PANEL, fg=TEXT, font=self.f_ui_b,
                 anchor="w").pack(fill="x", padx=14, pady=(0, 8))

        # Pannello toolchain (in basso)
        tools = tk.Frame(explorer, bg=PANEL_ALT, highlightbackground=BORDER, highlightthickness=1)
        tools.pack(side="bottom", fill="x", padx=10, pady=(0, 10))
        tk.Label(tools, text="TOOLCHAIN", bg=PANEL_ALT, fg=MUTED, font=self.f_section).pack(anchor="w", padx=10, pady=(8, 4))
        for name, label in TOOLS:
            row = tk.Frame(tools, bg=PANEL_ALT)
            row.pack(fill="x", padx=10, pady=2)
            dot = tk.Label(row, text="●", bg=PANEL_ALT, fg=DIM, font=(self.ui_family, 9))
            dot.pack(side="left")
            tk.Label(row, text=label, bg=PANEL_ALT, fg=TEXT, font=self.f_ui).pack(side="left", padx=(6, 0))
            state = tk.Label(row, text="", bg=PANEL_ALT, fg=MUTED, font=self.f_small)
            state.pack(side="right")
            self.tool_rows[name] = (dot, state)
        tk.Frame(tools, bg=PANEL_ALT, height=6).pack()

        FlatButton(explorer, "＋  Apri file…", self.open_file, font=self.f_ui).pack(
            side="bottom", fill="x", padx=10, pady=(6, 10))

        tree_frame = tk.Frame(explorer, bg=PANEL)
        tree_frame.pack(fill="both", expand=True, padx=(6, 2), pady=(0, 4))
        self.tree = ttk.Treeview(tree_frame, show="tree", selectmode="browse")
        tscroll = ttk.Scrollbar(tree_frame, orient="vertical", style="Studio.Vertical.TScrollbar",
                                command=self.tree.yview)
        self.tree.configure(yscrollcommand=tscroll.set)
        self.tree.tag_configure("dir", foreground=MUTED)
        self.tree.tag_configure("file", foreground=TEXT)
        self.tree.tag_configure("root", foreground=TEXT)
        self.tree.pack(side="left", fill="both", expand=True)
        tscroll.pack(side="right", fill="y")
        self.tree.bind("<Double-1>", self._tree_open)
        self.tree.bind("<Return>", self._tree_open)

    def _build_editor(self, editor_area):
        tabbar = tk.Frame(editor_area, bg=PANEL_ALT, height=40)
        tabbar.pack(fill="x")
        tabbar.pack_propagate(False)
        tab = tk.Frame(tabbar, bg=EDITOR_BG)
        tab.pack(side="left", fill="y")
        tk.Frame(tab, bg=ACCENT, height=2).pack(fill="x", side="top")
        inner = tk.Frame(tab, bg=EDITOR_BG)
        inner.pack(fill="both", expand=True, padx=16)
        self.tab_dot = tk.Label(inner, text="●", bg=EDITOR_BG, fg=GREEN, font=(self.ui_family, 8))
        self.tab_dot.pack(side="left")
        self.tab_name = tk.Label(inner, text="Senza titolo.asm", bg=EDITOR_BG, fg=TEXT,
                                 font=(self.mono_family, 10))
        self.tab_name.pack(side="left", padx=(8, 0))
        tk.Label(tabbar, text="ASM", bg=PANEL_HOVER, fg=MUTED, font=(self.ui_family, 8, "bold"),
                 padx=7, pady=1).pack(side="right", padx=12)
        self.file_meta = tk.Label(tabbar, text="", bg=PANEL_ALT, fg=MUTED, font=self.f_small)
        self.file_meta.pack(side="right", padx=4)

        # Barra di ricerca (nascosta)
        self.find_bar = tk.Frame(editor_area, bg=PANEL_ALT)
        self.find_var = tk.StringVar()
        self.find_entry = tk.Entry(self.find_bar, textvariable=self.find_var, bg=EDITOR_BG, fg=TEXT,
                                   insertbackground=TEXT, relief="flat", font=self.f_ui,
                                   highlightthickness=1, highlightbackground=BORDER,
                                   highlightcolor=ACCENT, exportselection=False)
        self.find_entry.pack(side="left", padx=(12, 6), pady=7, ipady=4)
        self.find_count = tk.Label(self.find_bar, text="", bg=PANEL_ALT, fg=MUTED, font=self.f_small, width=12, anchor="w")
        self.find_count.pack(side="left")
        FlatButton(self.find_bar, "✕", self.hide_find, kind="icon", font=self.f_ui, padx=8, pady=2).pack(side="right", padx=10)
        FlatButton(self.find_bar, "↓", lambda: self._find_step(True), kind="icon", font=self.f_ui, padx=8, pady=2).pack(side="right")
        FlatButton(self.find_bar, "↑", lambda: self._find_step(False), kind="icon", font=self.f_ui, padx=8, pady=2).pack(side="right")
        self.find_entry.bind("<KeyRelease>", lambda _e: self._highlight_matches())
        self.find_entry.bind("<Return>", lambda _e: self._find_step(True))
        self.find_entry.bind("<Shift-Return>", lambda _e: self._find_step(False))
        self.find_entry.bind("<Escape>", lambda _e: self.hide_find())

        scroll_x = ttk.Scrollbar(editor_area, orient="horizontal", style="Studio.Horizontal.TScrollbar")
        scroll_x.pack(side="bottom", fill="x")
        self.code_frame = tk.Frame(editor_area, bg=EDITOR_BG)
        self.code_frame.pack(fill="both", expand=True)

        self.gutter = tk.Canvas(self.code_frame, width=56, bg=GUTTER_BG, highlightthickness=0, takefocus=0)
        self.gutter.pack(side="left", fill="y")
        self.editor = tk.Text(self.code_frame, undo=True, maxundo=-1, padx=14, pady=10, bd=0,
                              bg=EDITOR_BG, fg=TEXT, insertbackground="#ffffff", insertwidth=2,
                              selectbackground=SELECT, selectforeground="#ffffff",
                              inactiveselectbackground="#1f3049", font=self.code_font, wrap="none",
                              spacing1=2, spacing3=2, highlightthickness=0,
                              tabs=(self.code_font.measure(" ") * 4,))
        scroll_y = ttk.Scrollbar(self.code_frame, orient="vertical", style="Studio.Vertical.TScrollbar",
                                 command=self.editor.yview)
        scroll_y.pack(side="right", fill="y")
        self.editor.pack(side="left", fill="both", expand=True)
        scroll_x.configure(command=self.editor.xview)
        self.editor.configure(yscrollcommand=lambda a, b: self._editor_scrolled(scroll_y, a, b),
                              xscrollcommand=scroll_x.set)

        self.editor.bind("<<Modified>>", self._on_modified)
        self.editor.bind("<KeyRelease>", self._on_key_release)
        self.editor.bind("<ButtonRelease-1>", self._on_key_release)
        self.editor.bind("<Configure>", lambda _e: self._redraw_gutter())
        self.editor.bind("<Tab>", self._insert_tab)
        self.editor.bind("<Return>", self._auto_indent)
        self.editor.bind("<Control-slash>", self._toggle_comment)
        self.editor.bind("<Control-MouseWheel>", lambda e: (self.zoom(1 if e.delta > 0 else -1), "break")[1])
        self.editor.bind("<Control-Button-4>", lambda _e: (self.zoom(1), "break")[1])
        self.editor.bind("<Control-Button-5>", lambda _e: (self.zoom(-1), "break")[1])
        for seq in ("<MouseWheel>", "<Button-4>", "<Button-5>"):
            self.gutter.bind(seq, self._gutter_wheel)

        for tag, color in SYNTAX_COLORS.items():
            self.editor.tag_configure(tag, foreground=color)
        self.editor.tag_configure("comment", font=self.code_italic)
        self.editor.tag_configure("label", font=self.code_bold)
        self.editor.tag_configure("current_line", background=CURRENT_LINE)
        self.editor.tag_configure("match", background="#4a3f1d", foreground="#ffe9a8")
        self.editor.tag_lower("current_line")
        self.editor.tag_raise("match")
        self.editor.tag_raise("sel")

    def _build_output(self, output_area):
        head = tk.Frame(output_area, bg=PANEL_ALT)
        head.pack(fill="x")
        tk.Label(head, text="OUTPUT", bg=PANEL_ALT, fg=MUTED, font=self.f_section).pack(side="left", padx=14, pady=8)
        FlatButton(head, "Pulisci", self.clear_output, kind="icon", font=self.f_small, padx=9, pady=2).pack(side="right", padx=(0, 10), pady=4)
        FlatButton(head, "Copia", self.copy_output, kind="icon", font=self.f_small, padx=9, pady=2).pack(side="right", pady=4)
        body = tk.Frame(output_area, bg=OUTPUT_BG)
        body.pack(fill="both", expand=True)
        self.output = tk.Text(body, bg=OUTPUT_BG, fg="#cad4e2", bd=0, padx=14, pady=8, font=self.out_font,
                              state="disabled", wrap="word", highlightthickness=0, spacing1=2, spacing3=2,
                              selectbackground=SELECT)
        oscroll = ttk.Scrollbar(body, orient="vertical", style="Studio.Vertical.TScrollbar", command=self.output.yview)
        self.output.configure(yscrollcommand=oscroll.set)
        oscroll.pack(side="right", fill="y")
        self.output.pack(side="left", fill="both", expand=True)
        self.output.tag_configure("success", foreground=GREEN)
        self.output.tag_configure("error", foreground=RED)
        self.output.tag_configure("warning", foreground=YELLOW)
        self.output.tag_configure("muted", foreground=MUTED)
        self.output.tag_configure("stamp", foreground="#465165")

    def _bind_shortcuts(self):
        shared = {
            "<Control-n>": self.new_file, "<Control-o>": self.open_file, "<Control-s>": self.save_file,
            "<Control-f>": self.show_find, "<F5>": self.run_executable, "<F7>": self.assemble_current,
            "<Control-plus>": lambda: self.zoom(1), "<Control-equal>": lambda: self.zoom(1),
            "<Control-KP_Add>": lambda: self.zoom(1), "<Control-minus>": lambda: self.zoom(-1),
            "<Control-KP_Subtract>": lambda: self.zoom(-1), "<Control-0>": self.zoom_reset,
        }
        for seq, fn in shared.items():
            handler = lambda _e, f=fn: (f(), "break")[1]
            self.root.bind_all(seq, handler)
            self.editor.bind(seq, handler)
        self.editor.bind("<Control-a>", lambda _e: (self.select_all(), "break")[1])
        self.editor.bind("<Control-y>", lambda _e: (self.redo(), "break")[1])

    # ── Toolchain ─────────────────────────────────────────────────────────
    def _tool_path(self, name: str) -> Path | None:
        for candidate in (self.project_root / "build" / name, self.project_root / "bin" / name):
            if candidate.is_file() and os.access(candidate, os.X_OK):
                return candidate
        found = shutil.which(name)
        return Path(found) if found else None

    def _update_tool_indicators(self) -> int:
        count = 0
        for name, _label in TOOLS:
            ok = self._tool_path(name) is not None
            count += ok
            dot, state = self.tool_rows[name]
            dot.configure(fg=GREEN if ok else RED)
            state.configure(text="pronto" if ok else "mancante", fg=MUTED if ok else RED)
        self.tools_var.set(f"Toolchain {count}/3")
        return count

    def _refresh_tool_status_silent(self):
        self._update_tool_indicators()

    def _refresh_tool_status(self):
        if self._update_tool_indicators() == 3:
            self._log("Toolchain ALL rilevata: assembler, linker e loader pronti.", "success")
        else:
            self._log("Toolchain non ancora completa. Premi 'Compila' per costruirla.", "warning")

    # ── Log / stato ───────────────────────────────────────────────────────
    def _log(self, message: str, tag: str | None = None):
        icon = {"success": "✔", "error": "✖", "warning": "▲"}.get(tag or "", "·")
        self.output.configure(state="normal")
        self.output.insert("end", time.strftime("%H:%M:%S") + "  ", "stamp")
        self.output.insert("end", icon + " ", tag or "muted")
        self.output.insert("end", message + "\n", tag or "")
        self.output.see("end")
        self.output.configure(state="disabled")

    @staticmethod
    def _classify(line: str) -> str | None:
        low = line.lower()
        if low.startswith(("errore", "all-ld:", "all-loader:")) or "error:" in low or " error" in low:
            return "error"
        if "warning" in low or "avviso" in low:
            return "warning"
        if low.startswith(("oggetto creato", "eseguibile creato", "all compilato")):
            return "success"
        if low.startswith(("comando terminato", "eseguibile:")):
            return "muted"
        return None

    def clear_output(self):
        self.output.configure(state="normal")
        self.output.delete("1.0", "end")
        self.output.configure(state="disabled")

    def copy_output(self):
        self.root.clipboard_clear()
        self.root.clipboard_append(self.output.get("1.0", "end-1c"))
        self._set_status("Output copiato negli appunti")

    def _set_status(self, text: str, kind: str = "ok"):
        self.status_var.set(text)
        self.status_dot.configure(fg={"ok": GREEN, "busy": YELLOW, "error": RED}.get(kind, GREEN))

    def _set_busy(self, busy: bool, label: str = "Pronto"):
        self.busy = busy
        self._set_status(label, "busy" if busy else "ok")
        for button in (self.build_button, self.assemble_button, self.link_button, self.run_button):
            button.set_enabled(not busy)
        if busy:
            self.progress.pack(side="left", padx=(12, 0))
            self.progress.start(12)
        else:
            self.progress.stop()
            self.progress.pack_forget()

    def _start_worker(self, label: str, operation):
        if self.busy:
            return
        self._set_busy(True, label)
        self._log(label + "…", "muted")

        def run():
            try:
                self.result_queue.put((True, operation()))
            except Exception as exc:
                self.result_queue.put((False, str(exc)))

        threading.Thread(target=run, daemon=True).start()

    def _poll_results(self):
        try:
            while True:
                ok, result = self.result_queue.get_nowait()
                self._set_busy(False, "Pronto")
                if ok:
                    if isinstance(result, dict):
                        for line in result.get("lines", []):
                            self._log(line, self._classify(line))
                        callback = result.get("callback")
                        if callback:
                            callback()
                    else:
                        self._log(str(result), "success")
                else:
                    for line in result.splitlines() or [result]:
                        self._log(line, "error")
                    self._set_status("Operazione fallita", "error")
                    messagebox.showerror("ALL Studio", result)
                self._refresh_tool_status_silent()
        except queue.Empty:
            pass
        self.root.after(100, self._poll_results)

    def _run_command(self, command: list[str], cwd: Path | None = None) -> tuple[int, str]:
        completed = subprocess.run(command, cwd=str(cwd or self.project_root),
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   text=True, errors="replace", check=False)
        output = completed.stdout.rstrip()
        lines = output.splitlines() if output else []
        lines.append(f"Comando terminato con codice {completed.returncode}: {' '.join(map(str, command))}")
        if completed.returncode != 0:
            raise RuntimeError("\n".join(lines))
        return completed.returncode, "\n".join(lines)

    # ── Esplora progetto ──────────────────────────────────────────────────
    def refresh_project_tree(self):
        if not hasattr(self, "tree"):
            return
        self.tree.delete(*self.tree.get_children())
        self.tree_items.clear()
        root_id = self.tree.insert("", "end", text=f"  {self.project_root.name}", open=True,
                                   values=(str(self.project_root), "dir"), tags=("root",))
        for folder in ("examples", "tests"):
            base = self.project_root / folder
            if not base.is_dir():
                continue
            dirs = {base: self.tree.insert(root_id, "end", text=f"📁  {folder}", open=True,
                                           values=(str(base), "dir"), tags=("dir",))}
            for item in sorted(base.rglob("*.asm")):
                rel = item.relative_to(base)
                if any(part.startswith(".") for part in rel.parts):
                    continue
                current = base
                for part in rel.parts[:-1]:
                    parent = current
                    current = current / part
                    if current not in dirs:
                        dirs[current] = self.tree.insert(dirs[parent], "end", text=f"📁  {part}", open=True,
                                                         values=(str(current), "dir"), tags=("dir",))
                node = self.tree.insert(dirs[item.parent], "end", text=f"◇  {item.name}",
                                        values=(str(item), "file"), tags=("file",))
                self.tree_items[str(item.resolve())] = node
        self._select_in_tree()

    def _select_in_tree(self):
        if self.current_file is None:
            return
        node = self.tree_items.get(str(self.current_file))
        if node:
            self.tree.selection_set(node)
            self.tree.see(node)

    def _tree_open(self, _event=None):
        selection = self.tree.selection()
        if not selection:
            return
        values = self.tree.item(selection[0], "values")
        if values and len(values) > 1 and values[1] == "file":
            self.load_file(Path(values[0]))

    # ── File ──────────────────────────────────────────────────────────────
    def _confirm_discard(self) -> bool:
        if not self.dirty:
            return True
        answer = messagebox.askyesnocancel("Modifiche non salvate", "Vuoi salvare le modifiche al file corrente?")
        if answer is None:
            return False
        if answer:
            return self.save_file()
        return True

    def _set_editor_content(self, content: str):
        self.editor.delete("1.0", "end")
        self.editor.insert("1.0", content)
        self.editor.edit_reset()
        self.editor.edit_modified(False)
        self.editor.mark_set("insert", "1.0")
        self.dirty = False
        self._update_file_label()
        self._highlight()
        self._redraw_gutter()
        self._update_cursor_info()

    def new_file(self, show_welcome=True):
        if self.dirty and not self._confirm_discard():
            return
        self.current_file = None
        self._set_editor_content(
            "; ALL Studio: nuovo programma (Linux ELF64 x86-64)\n"
            "; F7 assembla · Ctrl+/ commenta\n\n"
            "start:\n"
            "    mov rax, 60      ; sys_exit\n"
            "    mov rdi, 0       ; exit status\n"
            "    syscall\n")
        if show_welcome:
            self._set_status("Nuovo sorgente Assembly")

    def open_file(self):
        path = filedialog.askopenfilename(initialdir=self.project_root,
                                          filetypes=[("Assembly ALL", "*.asm"), ("Tutti i file", "*.*")])
        if path:
            self.load_file(Path(path))

    def load_file(self, path: Path):
        if self.dirty and not self._confirm_discard():
            return
        try:
            content = path.read_text(encoding="utf-8")
        except (OSError, UnicodeError) as exc:
            messagebox.showerror("Apertura file", str(exc))
            return
        self.current_file = path.resolve()
        self._set_editor_content(content)
        self._select_in_tree()
        self._set_status(f"Aperto {self.current_file.name}")

    def save_file(self) -> bool:
        if self.current_file is None:
            return self.save_file_as()
        try:
            self.current_file.parent.mkdir(parents=True, exist_ok=True)
            self.current_file.write_text(self.editor.get("1.0", "end-1c"), encoding="utf-8")
        except OSError as exc:
            messagebox.showerror("Salvataggio", str(exc))
            return False
        self.editor.edit_modified(False)
        self.dirty = False
        self._update_file_label()
        self.refresh_project_tree()
        self._log(f"Salvato {self.current_file}", "success")
        self._set_status(f"Salvato {self.current_file.name}")
        return True

    def save_file_as(self) -> bool:
        path = filedialog.asksaveasfilename(initialdir=self.project_root, defaultextension=".asm",
                                            filetypes=[("Assembly ALL", "*.asm"), ("Tutti i file", "*.*")])
        if not path:
            return False
        self.current_file = Path(path).resolve()
        return self.save_file()

    def save_file_if_needed(self):
        if self.current_file is None:
            return self.save_file_as()
        if self.dirty:
            return self.save_file()
        return True

    def _update_file_label(self):
        name = self.current_file.name if self.current_file else "Senza titolo.asm"
        self.tab_name.configure(text=name)
        self.tab_dot.configure(fg=YELLOW if self.dirty else GREEN)
        if self.current_file is None:
            meta = "non salvato"
        else:
            try:
                meta = str(self.current_file.relative_to(self.project_root))
            except ValueError:
                meta = str(self.current_file)
        self.file_meta.configure(text=meta + ("  ·  modificato" if self.dirty else ""))
        self.root.title(f"{'● ' if self.dirty else ''}{name} — ALL Studio {APP_VERSION}")

    # ── Editor: modifica, cursore, gutter ─────────────────────────────────
    def undo(self):
        try:
            self.editor.edit_undo()
        except tk.TclError:
            pass

    def redo(self):
        try:
            self.editor.edit_redo()
        except tk.TclError:
            pass

    def select_all(self):
        self.editor.tag_add("sel", "1.0", "end-1c")

    def _on_modified(self, _event=None):
        if self.editor.edit_modified():
            self.dirty = True
            self.editor.edit_modified(False)
            self._update_file_label()
            self.root.after_idle(self._redraw_gutter)
            self._schedule_highlight()

    def _on_key_release(self, _event=None):
        self.root.after_idle(self._redraw_gutter)
        self._update_cursor_info()

    def _schedule_highlight(self):
        if self.highlight_job:
            self.root.after_cancel(self.highlight_job)
        self.highlight_job = self.root.after(150, self._after_edit)

    def _after_edit(self):
        self._highlight()
        self._update_cursor_info()
        if self.find_visible:
            self._highlight_matches()

    def _update_cursor_info(self):
        line, col = self.editor.index("insert").split(".")
        info = f"Ln {line}, Col {int(col) + 1}"
        if self.editor.tag_ranges("sel"):
            count = len(self.editor.get("sel.first", "sel.last"))
            info += f"  ({count} selezionati)"
        self.cursor_var.set(info)
        self.editor.tag_remove("current_line", "1.0", "end")
        self.editor.tag_add("current_line", "insert linestart", "insert lineend+1c")

    def _redraw_gutter(self, _event=None):
        g = self.gutter
        g.delete("all")
        last = int(self.editor.index("end-1c").split(".")[0])
        width = self.gutter_font.measure("0") * max(3, len(str(last))) + 28
        if int(g.cget("width")) != width:
            g.configure(width=width)
        current = int(self.editor.index("insert").split(".")[0])
        index = self.editor.index("@0,0")
        while True:
            info = self.editor.dlineinfo(index)
            if info is None:
                break
            line = int(index.split(".")[0])
            top, height = info[1], info[3]
            if line == current:
                g.create_rectangle(0, top, width, top + height, fill=CURRENT_LINE, outline="")
            g.create_text(width - 14, top + height / 2, text=str(line), anchor="e", font=self.gutter_font,
                          fill=TEXT if line == current else "#4d596b")
            if line >= last:
                break
            index = self.editor.index(f"{line + 1}.0")
        g.create_line(width - 1, 0, width - 1, g.winfo_height() + 2, fill=BORDER)

    def _editor_scrolled(self, scrollbar, first, last):
        scrollbar.set(first, last)
        self._redraw_gutter()

    def _gutter_wheel(self, event):
        up = getattr(event, "num", 0) == 4 or getattr(event, "delta", 0) > 0
        self.editor.yview_scroll(-3 if up else 3, "units")
        return "break"

    def _insert_tab(self, _event=None):
        self.editor.insert("insert", "    ")
        return "break"

    def _auto_indent(self, _event=None):
        if self.editor.tag_ranges("sel"):
            self.editor.delete("sel.first", "sel.last")
        before = self.editor.get("insert linestart", "insert")
        indent = before[:len(before) - len(before.lstrip(" \t"))]
        if before.strip().endswith(":") and not before.strip().startswith(";"):
            indent = indent or "    "
        self.editor.insert("insert", "\n" + indent)
        self.editor.see("insert")
        return "break"

    def _toggle_comment(self, _event=None):
        try:
            start = self.editor.index("sel.first linestart")
            last = self.editor.index("sel.last")
            end = self.editor.index("sel.last -1c lineend" if last.endswith(".0") and last != start else "sel.last lineend")
        except tk.TclError:
            start = self.editor.index("insert linestart")
            end = self.editor.index("insert lineend")
        lines = self.editor.get(start, end).splitlines()
        replacement = []
        for line in lines:
            stripped = line.lstrip()
            pos = len(line) - len(stripped)
            if stripped.startswith(";"):
                replacement.append(line[:pos] + stripped[1:].lstrip())
            else:
                replacement.append(line[:pos] + "; " + stripped)
        self.editor.delete(start, end)
        self.editor.insert(start, "\n".join(replacement))
        return "break"

    # ── Zoom ──────────────────────────────────────────────────────────────
    def zoom(self, delta: int):
        self._set_font_size(self.font_size + delta)

    def zoom_reset(self):
        self._set_font_size(DEFAULT_SIZE)

    def _set_font_size(self, size: int):
        self.font_size = max(8, min(30, size))
        for f in (self.code_font, self.code_bold, self.code_italic):
            f.configure(size=self.font_size)
        self.gutter_font.configure(size=max(7, self.font_size - 1))
        self.editor.configure(tabs=(self.code_font.measure(" ") * 4,))
        self._redraw_gutter()
        self._set_status(f"Zoom {round(self.font_size / DEFAULT_SIZE * 100)}%")

    # ── Evidenziazione sintassi ───────────────────────────────────────────
    def _highlight(self):
        self.highlight_job = None
        tags = tuple(SYNTAX_COLORS)
        for tag in tags:
            self.editor.tag_remove(tag, "1.0", "end")
        ranges: dict[str, list[str]] = {tag: [] for tag in tags}
        text = self.editor.get("1.0", "end-1c")
        for number, line in enumerate(text.split("\n"), start=1):
            if not line.strip():
                continue
            pos = 0
            label = LABEL_RE.match(line)
            if label:
                ranges["label"] += [f"{number}.{label.start(1)}", f"{number}.{label.end(1)}"]
                pos = label.end(1)
            for token in TOKEN_RE.finditer(line, pos):
                ranges[token.lastgroup] += [f"{number}.{token.start()}", f"{number}.{token.end()}"]
        for tag, rng in ranges.items():
            if rng:
                self.editor.tag_add(tag, *rng)

    # ── Trova ─────────────────────────────────────────────────────────────
    def show_find(self):
        if not self.find_visible:
            self.find_bar.pack(fill="x", before=self.code_frame)
            self.find_visible = True
        if self.editor.tag_ranges("sel"):
            selected = self.editor.get("sel.first", "sel.last")
            if "\n" not in selected:
                self.find_var.set(selected)
        self.find_entry.focus_set()
        self.find_entry.select_range(0, "end")
        self._highlight_matches()

    def hide_find(self):
        self.find_bar.pack_forget()
        self.find_visible = False
        self.editor.tag_remove("match", "1.0", "end")
        self.editor.focus_set()

    def _highlight_matches(self) -> int:
        self.editor.tag_remove("match", "1.0", "end")
        term = self.find_var.get()
        count, start = 0, "1.0"
        while term:
            pos = self.editor.search(term, start, stopindex="end", nocase=True)
            if not pos:
                break
            end = f"{pos}+{len(term)}c"
            self.editor.tag_add("match", pos, end)
            count += 1
            start = end
        self.find_count.configure(text=f"{count} risultati" if term else "")
        return count

    def _find_step(self, forward: bool = True):
        term = self.find_var.get()
        if not term or not self._highlight_matches():
            return
        has_sel = bool(self.editor.tag_ranges("sel"))
        if forward:
            start = self.editor.index("sel.last") if has_sel else self.editor.index("insert")
            pos = (self.editor.search(term, start, stopindex="end", nocase=True)
                   or self.editor.search(term, "1.0", stopindex="end", nocase=True))
        else:
            start = self.editor.index("sel.first") if has_sel else self.editor.index("insert")
            pos = (self.editor.search(term, start, stopindex="1.0", backwards=True, nocase=True)
                   or self.editor.search(term, "end", stopindex="1.0", backwards=True, nocase=True))
        if pos:
            self.editor.tag_remove("sel", "1.0", "end")
            self.editor.tag_add("sel", pos, f"{pos}+{len(term)}c")
            self.editor.mark_set("insert", pos)
            self.editor.see(pos)
            self._update_cursor_info()
            self._redraw_gutter()

    # ── Build ─────────────────────────────────────────────────────────────
    def build_toolchain(self):
        if not (self.project_root / "CMakeLists.txt").is_file():
            messagebox.showerror("Build", "CMakeLists.txt non trovato nella cartella del progetto.")
            return

        def operation():
            commands = [
                ["cmake", "-S", str(self.project_root), "-B", str(self.project_root / "build"), "-DCMAKE_BUILD_TYPE=Release"],
                ["cmake", "--build", str(self.project_root / "build"), "--parallel"],
            ]
            logs: list[str] = []
            for command in commands:
                _, output = self._run_command(command)
                logs.extend(output.splitlines())
            return {"lines": logs + ["ALL compilato correttamente."], "callback": self._refresh_tool_status_silent}

        self._start_worker("Compilazione toolchain", operation)

    def _artifact_for_source(self, source: Path) -> Path:
        try:
            relative = source.resolve().relative_to(self.project_root)
            stem = "_".join(relative.with_suffix("").parts)
        except ValueError:
            stem = source.stem
        safe = "".join(ch if ch.isalnum() or ch in "-_" else "_" for ch in stem)
        return self.artifacts / f"{safe}.o"

    def assemble_current(self):
        if self.busy:
            return
        if not self.save_file_if_needed():
            return
        if self.current_file is None:
            messagebox.showinfo("Assembler", "Salva prima il sorgente Assembly.")
            return
        assembler = self._tool_path("all-tool")
        if assembler is None:
            messagebox.showwarning("Assembler", "Assembler non trovato. Premi prima 'Compila'.")
            return
        source = self.current_file
        output = self._artifact_for_source(source)

        def operation():
            output.parent.mkdir(parents=True, exist_ok=True)
            _, log = self._run_command([str(assembler), str(source), str(output)])

            def done():
                self.last_object = output
                self.refresh_project_tree()

            return {"lines": log.splitlines() + [f"Oggetto creato: {output}"], "callback": done}

        self._start_worker(f"Assemblaggio {source.name}", operation)

    def link_objects(self):
        linker = self._tool_path("all-ld")
        if linker is None:
            messagebox.showwarning("Linker", "Linker non trovato. Premi prima 'Compila'.")
            return
        chosen = filedialog.askopenfilenames(initialdir=self.artifacts if self.artifacts.exists() else self.project_root,
                                             title="Seleziona uno o più oggetti ELF",
                                             filetypes=[("Oggetti ELF", "*.o"), ("Tutti i file", "*.*")])
        if not chosen:
            return
        entry = simpledialog.askstring("Entry point", "Simbolo di ingresso:", initialvalue="start", parent=self.root)
        if entry is None:
            return
        output = filedialog.asksaveasfilename(initialdir=self.artifacts, initialfile="programma",
                                              title="Salva eseguibile collegato",
                                              filetypes=[("ELF eseguibile", "*"), ("Tutti i file", "*.*")])
        if not output:
            return
        output_path = Path(output).resolve()
        command = [str(linker), "-e", entry, "-o", str(output_path), *chosen]

        def operation():
            _, log = self._run_command(command)

            def done():
                self.last_executable = output_path

            return {"lines": log.splitlines() + [f"Eseguibile creato: {output_path}"], "callback": done}

        self._start_worker("Linking ELF", operation)

    def run_executable(self):
        loader = self._tool_path("all-loader")
        if loader is None:
            messagebox.showwarning("Loader", "Loader non trovato. Premi prima 'Compila'.")
            return
        target = self.last_executable
        if target is None or not target.exists():
            selected = filedialog.askopenfilename(initialdir=self.artifacts if self.artifacts.exists() else self.project_root,
                                                  title="Seleziona eseguibile ALL",
                                                  filetypes=[("Eseguibile", "*"), ("Tutti i file", "*.*")])
            if not selected:
                return
            target = Path(selected).resolve()
        executable = target

        def operation():
            completed = subprocess.run([str(loader), str(executable)], cwd=str(self.project_root),
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       text=True, errors="replace", check=False)
            lines = completed.stdout.rstrip().splitlines() if completed.stdout.rstrip() else []
            if completed.returncode < 0:
                lines.append(f"ERRORE: il programma è terminato per segnale {-completed.returncode}.")
            else:
                lines.append(f"Programma terminato con exit status {completed.returncode}.")
            lines.append(f"Eseguibile: {executable}")
            return {"lines": lines}

        self._start_worker(f"Esecuzione {executable.name}", operation)

    # ── Aiuto ─────────────────────────────────────────────────────────────
    def open_readme(self):
        readme = self.project_root / "README.md"
        if readme.exists():
            self.load_file(readme)
        else:
            messagebox.showinfo("README", "README.md non trovato.")

    def about(self):
        messagebox.showinfo("Informazioni su ALL Studio",
                            f"ALL Studio {APP_VERSION}\nInterfaccia grafica per ALL Assembler, ALL Linker e ALL Loader.\n\n"
                            "Richiede Python 3 e Tkinter. Destinata a Linux x86-64.")

    def close(self):
        if self._confirm_discard():
            self.root.destroy()


def main():
    parser = argparse.ArgumentParser(description="Interfaccia grafica di ALL")
    parser.add_argument("--project-root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    root = tk.Tk()
    AllStudio(root, args.project_root)
    root.mainloop()


if __name__ == "__main__":
    main()