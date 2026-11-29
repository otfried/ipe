FROM python:3.12-slim

# Prevent Python from writing .pyc files & buffer stdout/stderr
ENV PYTHONUNBUFFERED=1 DEBIAN_FRONTEND=noninteractive

# TeX Live: add more texlive-* packages here if documents need them
RUN apt-get update && apt-get install -y --no-install-recommends \
        texlive-latex-base texlive-latex-recommended texlive-latex-extra \
        texlive-fonts-recommended texlive-plain-generic \
        texlive-xetex texlive-luatex lmodern fontconfig util-linux \
    && rm -rf /var/lib/apt/lists/*

COPY fonts/ /usr/share/fonts/
RUN chmod -R a+rX /usr/share/fonts && fc-cache -f

# Unprivileged user running LaTeX (and the web server)
RUN useradd --create-home --uid 1000 latex
USER latex
ENV HOME=/home/latex

# Warm up font and format caches so the first request is not slow
RUN mkdir /tmp/warm && cd /tmp/warm \
    && printf '\\documentclass{article}\\usepackage{amsmath,amssymb}\\begin{document}$x^2$\\end{document}\n' > p.tex \
    && printf '\\documentclass{article}\\usepackage{fontspec}\\begin{document}Hello\\end{document}\n' > f.tex \
    && pdflatex -no-shell-escape -interaction=nonstopmode p.tex \
    && xelatex -no-shell-escape -interaction=nonstopmode f.tex \
    && lualatex -no-shell-escape -interaction=nonstopmode f.tex \
    && rm -rf /tmp/warm

WORKDIR /app

COPY requirements.txt .
RUN pip install --user --no-cache-dir -r requirements.txt
ENV PATH=/home/latex/.local/bin:$PATH

# Copy application code
COPY main.py .

# Cloud Run injects PORT environment variable dynamically
ENV PORT=8080
EXPOSE 8080

# one worker; Cloud Run --concurrency should match the thread count
CMD exec gunicorn --bind :$PORT --workers 1 --threads 4 --timeout 0 main:app
