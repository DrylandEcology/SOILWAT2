#------------------------------------------------------------------------------#
# Check if output from two simulation runs (or two sets of runs) is equal
#
# Values are compared with the default tolerance of `all.equal()` which applies
# to the mean of all differences; additionally, no single difference may exceed
# that tolerance (see `compareValues()`).
# Attributes of netCDFs are not compared.
#
# Run this script as follows
# ```
#   Rscript \
#       tools/rscripts/Rscript__SW2_checkOutputEquality.R \
#       --mode=<txt|nc> \
#       --path1=<output directory 1, i.e., the reference> \
#       --path2=<output directory 2> \
#       --exclude=<ignore files whose names contain this text> \
#       --jobs=<number of parallel processes> \
#       --sets
# ```
#
# Argument `--sets` indicates that `path1` and `path2` each contain a set of
# runs, i.e., compare `<path1>/<run>/Output` and `<path2>/<run>/Output` for
# every `<run>`.
#
# Files differ if they are missing in directory 2 or if they cannot be read.
# Files that are missing in directory 1 (the reference) are ignored, except that
# runs of two sets must produce the same files.
#
# The script prints names of files that differ (or, with `--sets`, names of
# runs that differ), one per line, and exits with status
#   * 0: all values are identical and both directories contain the same files
#   * 2: all values are equal within tolerance
#   * 1: differences (or errors, or no output files)
#------------------------------------------------------------------------------#

#------ Command line arguments ------
args <- commandArgs(trailingOnly = TRUE)

getArg <- function(name, default = NULL) {
  tag <- paste0("--", name, "=")
  ids <- which(startsWith(args, tag))
  if (length(ids) > 0L) {
    substring(args[[ids[[1L]]]], nchar(tag) + 1L)
  } else if (is.null(default)) {
    stop("--", name, " is a required argument", call. = FALSE)
  } else {
    default
  }
}

mode <- match.arg(getArg("mode"), choices = c("txt", "nc"))
path1 <- getArg("path1")
path2 <- getArg("path2")
exclude <- getArg("exclude", default = "")
jobs <- as.integer(getArg("jobs", default = "1"))
hasSets <- "--sets" %in% args

stopifnot(
  isTRUE(jobs > 0L),
  mode != "nc" || requireNamespace("ncdf4", quietly = TRUE)
)


#------ Functions ------
tmp <- grep("^--file=", commandArgs(trailingOnly = FALSE), value = TRUE)
dirScript <- dirname(sub("--file=", "", tmp[[1L]], fixed = TRUE))
source(file.path(dirScript, "Functions_compareOutput.R"))

listOutput <- function(path) {
  pattern <- if (mode == "nc") "[.]nc$" else "[.]csv$"
  res <- list.files(path, pattern = pattern)
  if (nzchar(exclude)) {
    res <- res[!grepl(exclude, res, fixed = TRUE)]
  }
  res
}


#------ Locate output files ------
runs <- if (hasSets) {
  lapply(c(path1, path2), list.dirs, full.names = FALSE, recursive = FALSE) |>
    unlist() |>
    unique()
} else {
  ""
}

dirs1 <- if (hasSets) file.path(path1, runs, "Output") else path1
dirs2 <- if (hasSets) file.path(path2, runs, "Output") else path2

fnames1 <- lapply(dirs1, listOutput)
fnames2 <- lapply(dirs2, listOutput)

# Some runs of a set are expected to produce no output
isMissing <- if (hasSets) {
  !mapply(identical, fnames1, fnames2)
} else {
  lengths(fnames1) == 0L
}

ids <- rep(seq_along(fnames1), times = lengths(fnames1))
fnames <- as.character(unlist(fnames1))
files1 <- file.path(dirs1[ids], fnames)
files2 <- file.path(dirs2[ids], fnames)


#------ Compare output files ------
# Each process receives every n-th file: sort by size to balance the load
ks <- order(file.size(files1), decreasing = TRUE)

if (jobs > 1L && mode == "nc" && length(ks) > 0L) {
  # The first use of `ncdf4` within a forked process crashes on macOS
  # unless the parent process has used `ncdf4` before
  invisible(compareFiles(files1[[ks[[1L]]]], files1[[ks[[1L]]]], mode))
}

tmp <- suppressWarnings(
  parallel::mclapply(
    ks,
    function(k) compareFiles(files1[[k]], files2[[k]], mode),
    mc.cores = jobs
  )
)

# Files are considered different if their process died
res <- rep(2L, length(ks))
res[ks] <- vapply(
  tmp,
  function(x) if (is.integer(x)) x else 2L,
  FUN.VALUE = NA_integer_
)


#------ Report ------
if (hasSets) {
  writeLines(runs[isMissing | seq_along(runs) %in% ids[res == 2L]])
} else if (isMissing) {
  writeLines("No output files located.")
} else if (any(res == 2L)) {
  writeLines(
    paste(
      shQuote(fnames[res == 2L]),
      "and reference differ beyond tolerance."
    )
  )
}

status <- if (any(isMissing) || any(res == 2L)) {
  1L
} else if (any(res == 1L) || !identical(fnames1, fnames2)) {
  2L
} else {
  0L
}

quit(save = "no", status = status)
