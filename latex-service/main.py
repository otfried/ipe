#
# Latex compilation service for Ipe Web
#
# Accepts a tar file containing the single file "ipetemp.tex", runs
# LaTeX once on it, and returns the PDF (or the log file on failure).
#

import io
import os
import signal
import subprocess
import tarfile
import tempfile

from flask import Flask, Response, abort, redirect, request

# --------------------------------------------------------------------

COMMANDS = ("pdflatex", "lualatex", "xelatex")
MAX_UPLOAD = 2 * 1024 * 1024  # bytes, for the whole request
MAX_TEX_SIZE = 1024 * 1024  # bytes, for ipetemp.tex
TIMEOUT = 60  # seconds, wall clock
CPU_LIMIT = 60  # seconds
MAX_FILE_SIZE = 64 * 1024 * 1024  # bytes, for any file written by LaTeX

# in debug, serve Ipe Web from 'firebase/dist'
# in production, that folder will not exist, so Flask will not serve static files
app = Flask(__name__, static_url_path="", static_folder="firebase/dist")
app.config["MAX_CONTENT_LENGTH"] = MAX_UPLOAD

# --------------------------------------------------------------------


def text_response(text: str, status: int) -> Response:
    return Response(text, status=status, content_type="text/plain; charset=utf-8")


def extract_tex(data: bytes) -> bytes | None:
    """Return the contents of ipetemp.tex if data is a tar with only that file."""
    try:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as tar:
            members = tar.getmembers()
            if len(members) != 1:
                return None
            m = members[0]
            if not m.isreg() or m.name not in ("ipetemp.tex", "./ipetemp.tex"):
                return None
            if m.size > MAX_TEX_SIZE:
                return None
            f = tar.extractfile(m)
            return None if f is None else f.read()
    except tarfile.TarError:
        return None


def run_latex(command: str, workdir: str) -> tuple[bool, bool]:
    """Run LaTeX once in workdir.  Return (timed_out, exited_successfully)."""
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": os.environ.get("HOME", "/tmp"),
        "LC_ALL": "C.UTF-8",
        "TEXMFOUTPUT": workdir,
        "openout_any": "p",
        "shell_escape": "f",
    }
    # luaotfload fails under paranoid input mode, so lualatex can read other files
    if command != "lualatex":
        env["openin_any"] = "p"
    args = [
        "prlimit",
        f"--cpu={CPU_LIMIT}",
        f"--fsize={MAX_FILE_SIZE}",
        "--core=0",
        "--",
        command,
        "-no-shell-escape",
        "-interaction=nonstopmode",
        "ipetemp.tex",
    ]
    proc = subprocess.Popen(
        args,
        cwd=workdir,
        env=env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        start_new_session=True,
    )
    timed_out = False
    try:
        proc.wait(timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        timed_out = True
    finally:
        # kill the whole process group, also on timeout or normal exit
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait()
    return timed_out, not timed_out and proc.returncode == 0


@app.route("/data", methods=["POST"])
def latex() -> Response:
    command = request.args.get("command")
    target = request.args.get("target")
    if target != "ipetemp.tex" or command not in COMMANDS:
        abort(400)
    file = request.files.get("file")
    if file is None:
        abort(400)
    tex = extract_tex(file.read())
    if tex is None:
        return text_response("Input must be a tar file containing ipetemp.tex\n", 400)

    with tempfile.TemporaryDirectory(prefix="latex-") as workdir:
        with open(os.path.join(workdir, "ipetemp.tex"), "wb") as f:
            f.write(tex)
        timed_out, ok = run_latex(command, workdir)

        pdf_path = os.path.join(workdir, "ipetemp.pdf")
        if ok and os.path.exists(pdf_path):
            with open(pdf_path, "rb") as f:
                return Response(f.read(), content_type="application/pdf")

        log = ""
        try:
            with open(os.path.join(workdir, "ipetemp.log"), "rb") as f:
                log = f.read().decode("utf-8", errors="replace")
        except OSError:
            pass
        if timed_out:
            log += f"\n! Compilation timed out after {TIMEOUT} seconds.\n"
        elif not log:
            log = f"! {command} failed without producing a log file.\n"
        return text_response(log, 400)


# ----------------------------------------------------------------------


@app.route("/")
def index():
    return redirect("/index.html")


# ----------------------------------------------------------------------
