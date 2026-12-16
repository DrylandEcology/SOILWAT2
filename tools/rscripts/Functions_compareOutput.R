#------------------------------------------------------------------------------#
# Functions to compare output from two simulation runs
#
# These functions are used by
#   * `Rscript__SW2_checkOutputEquality.R`
#   * `Rscript__SW2_compareOutputNC.R`
#------------------------------------------------------------------------------#

#' Read values of all variables from a netCDF
#'
#' Uses `ncdf4` because `RNetCDF::open.nc()` runs a garbage collection for each
#' opened file which dominates run time if many files are read.
#'
#' @param fname File name of a netCDF.
#' @param raw Logical. If `TRUE`, then return values as stored, i.e.,
#'   missing values are represented by their fill value and packed values are
#'   not unpacked. If `FALSE`, then missing values are `NA` and values are
#'   unpacked.
#'
#' @return A named list with the values of each variable (including coordinate
#'   variables) without degenerate dimensions.
readNC <- function(fname, raw = TRUE) {
  nc <- ncdf4::nc_open(fname, suppress_dimvals = TRUE)
  on.exit(ncdf4::nc_close(nc))

  # `ncdf4` lists coordinate variables as dimensions
  hasCoord <- vapply(
    nc[["dim"]],
    function(d) isTRUE(d[["dimvarid"]][["id"]] >= 0L),
    FUN.VALUE = NA
  )
  vars <- c(names(nc[["var"]]), names(nc[["dim"]])[hasCoord])

  lapply(
    stats::setNames(nm = vars),
    function(var) {
      x <- ncdf4::ncvar_get(nc, varid = var, raw_datavals = raw)
      # `ncdf4` returns 1-dimensional arrays
      if (length(dim(x)) == 1L) as.vector(x) else x
    }
  )
}

#' Read values of a csv file
readCSV <- function(fname) {
  # Specifying the type of columns avoids slow type conversions
  tryCatch(
    utils::read.csv(fname, colClasses = "numeric"),
    error = function(e) utils::read.csv(fname)
  )
}

#' Check if no value differs by more than the tolerance
#'
#' `all.equal()` evaluates the mean of all differences; thus, rounding noise in
#' many values can hide a large difference in a few values. Here, each
#' difference is evaluated relative to the larger of the value itself and the
#' mean of all values that differ (or it is evaluated as absolute difference if
#' that is smaller than the tolerance as `all.equal()` does).
#'
#' @param x,y Two vectors for which `all.equal(x, y)` is `TRUE`.
#' @param tolerance Numeric value.
hasNoLargeDifference <- function(x, y, tolerance) {
  if (!is.numeric(x)) {
    return(TRUE)
  }
  ids <- which(x != y)
  if (length(ids) == 0L) {
    return(TRUE)
  }
  x <- as.double(x[ids])
  scale <- pmax(abs(x), mean(abs(x)))
  scale[scale <= tolerance] <- 1.0
  all(abs(x - y[ids]) <= tolerance * scale)
}

#' Compare two named lists of variables (or two data frames)
#'
#' @param x,y Named lists with the same order of elements.
#' @param tolerance Numeric value, see `all.equal()`.
#'
#' @return 0 if identical, 1 if equal within tolerance, and 2 if different.
compareValues <- function(x, y, tolerance = sqrt(.Machine[["double.eps"]])) {
  if (identical(x, y)) {
    0L
  } else if (
    isTRUE(all.equal(x, y, tolerance = tolerance)) &&
      all(
        mapply(
          hasNoLargeDifference,
          x,
          y,
          MoreArgs = list(tolerance = tolerance)
        )
      )
  ) {
    1L
  } else {
    2L
  }
}

#' Compare two files
#'
#' @param f1,f2 File names.
#' @param mode `"nc"` or `"txt"` (csv files).
#'
#' @return 0 if values are identical, 1 if values are equal within tolerance,
#'   and 2 if files are different, missing, or not readable.
compareFiles <- function(f1, f2, mode = c("nc", "txt")) {
  mode <- match.arg(mode)

  if (!all(file.exists(f1, f2))) {
    return(2L)
  }

  # `ncdf4` prints error messages to the console
  sink(nullfile())
  on.exit(sink())

  tryCatch(
    {
      # Bytes of netCDFs always differ (due to attribute "creation_date")
      if (mode == "txt" && hasIdenticalBytes(f1, f2)) {
        0L
      } else {
        fun <- if (mode == "nc") readNC else readCSV
        compareValues(fun(f1), fun(f2))
      }
    },
    error = function(e) 2L
  )
}

hasIdenticalBytes <- function(f1, f2) {
  n <- file.size(f1)
  n == file.size(f2) &&
    identical(readBin(f1, what = "raw", n = n), readBin(f2, "raw", n = n))
}
