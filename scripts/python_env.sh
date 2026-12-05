# Picks how to run the Python helpers. Sourced by run.sh and plot.sh.
#
# Uses uv when it is installed (it supplies matplotlib for plot.py on the fly).
# Otherwise it falls back to python3, then python. Without uv, plot.py needs
# matplotlib installed for that interpreter; if it is missing, graphs are
# skipped with a message and the CSV summaries still get written.
#
# Sets:
#   summarize_python  command array for summarize.py (standard library only)
#   plot_python       command array for plot.py, or empty if graphs are skipped

summarize_python=()
plot_python=()

if command -v uv >/dev/null 2>&1; then
    summarize_python=(uv run python)
    plot_python=(uv run --with matplotlib python)
else
    for candidate in python3 python; do
        if command -v "$candidate" >/dev/null 2>&1; then
            summarize_python=("$candidate")
            break
        fi
    done

    if ((${#summarize_python[@]} == 0)); then
        echo "python_env: neither uv nor python3 nor python is installed" >&2
        exit 1
    fi

    if "${summarize_python[@]}" -c "import matplotlib" >/dev/null 2>&1; then
        plot_python=("${summarize_python[@]}")
    else
        echo "python_env: uv not found and ${summarize_python[0]} has no matplotlib," \
            "so graphs will be skipped" >&2
    fi
fi
