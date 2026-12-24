#------ . ------
#------ Functions ------
countDims <- function(domSizes, isGridded) {
  stopifnot(grepl("x", domSizes, fixed = TRUE) == isGridded)

  res <- vector(mode = "list", length = length(domSizes))
  res[isGridded] <- strsplit(domSizes[isGridded], split = "x", fixed = TRUE) |>
    lapply(FUN = as.integer)
  res[!isGridded] <- as.integer(domSizes[!isGridded])
  res
}

countRuns <- function(nDomDims) {
  vapply(nDomDims, prod, FUN.VALUE = NA_real_) |> as.integer()
}


exampleSite <- function(crs = "WGS84") {
  c(lon = -105.58, lat = 39.59) |>
    sf::st_point() |>
    sf::st_sfc(crs = "WGS84") |>
    sf::st_transform(crs = crs)
}

locateExampleSite <- function(sites, crs = sf::st_crs(sites)) {
  stopifnot(requireNamespace("sf"), requireNamespace("units"))
  tmp <- sf::st_is_within_distance(
    sites,
    y = exampleSite(crs),
    dist = units::set_units(1L, "m"),
    sparse = FALSE
  )
  which(tmp[, 1L])
}

getRunIDs <- function(nRuns, kcrs, es, grids) {
  ids <- if (identical(nRuns, 1L)) {
    es[[kcrs]]
  } else if (identical(nRuns, 2L)) {
    c(2L, es[[kcrs]])
  } else if (identical(nRuns, length(grids[[kcrs]]))) {
    # All sites/grid cells of the grid layout
    seq_along(grids[[kcrs]])
  } else {
    stop("Not implemented number of runs: ", nRuns)
  }
  stopifnot(length(unique(ids)) == nRuns)
  ids
}

copyInputTemplateNC <- function(filename, template, crsType, list_xyvars) {
  if (identical(crsType, "projected")) {
    # Remove geographic variables and crs if projected
    res <- try(
      system2(
        command = "ncks",
        # -C = do not add associated variables (e.g., lat) to the extraction
        # -h = do not write to the history global attribute
        # -x = invert selection made by -v
        # -v = list of variables to operate on
        args = paste(
          "-C -h -x",
          "-v",
          paste(c(list_xyvars[["geographic"]], "crs_geogsc"), collapse = ","),
          template,
          filename
        )
      ),
      silent = TRUE
    )

    if (inherits(res, "try-error")) {
      stop(res)
    }

    res == 0L && is.null(attributes(res))
  } else {
    file.copy(
      from = template,
      to = filename,
      copy.mode = TRUE,
      copy.date = TRUE
    )
  }
}

#' Copy a netCDF with a contiguous subset of time steps
#'
#' @param filename Path to the new netCDF (overwritten if it exists).
#' @param template Path to the netCDF that is subset.
#' @param idsTime Contiguous indices (base1) of the time steps to copy.
#' @param timeName Name of the time dimension.
#'
#' @return A logical value: `TRUE` if the netCDF was created.
#' @noRd
copyTimeSubsetNC <- function(filename, template, idsTime, timeName = "time") {
  stopifnot(
    length(idsTime) > 0L,
    all(diff(idsTime) == 1L)
  )

  res <- system2(
    command = "ncks",
    # -O = overwrite output file
    # -h = do not write to the history global attribute
    # -d = hyperslab of a dimension (indices are base0)
    args = paste(
      "-O -h",
      "-d",
      paste0(
        timeName,
        ",",
        idsTime[[1L]] - 1L,
        ",",
        idsTime[[length(idsTime)]] - 1L
      ),
      template,
      filename
    )
  )

  identical(res, 0L) && file.exists(filename)
}

#' Rewrite a netCDF so that a variable has the requested storage layout
#'
#' @param filename Path to the netCDF; the file is replaced.
#' @param variable Name of the variable that is checked for the requested
#' layout (all variables of the file are rewritten).
#' @param storage Either "contiguous" or chunk sizes separated by ";"
#' in the order of the dimensions of the variable as written by `ncdump`,
#' e.g., "2;1" for `domain(y, x)` and "4" for `domain(site)`.
#' @noRd
setStorageNC <- function(filename, variable, storage) {
  stopifnot(requireNamespace("RNetCDF"))

  getInfo <- function() {
    nc <- RNetCDF::open.nc(filename)
    on.exit(RNetCDF::close.nc(nc), add = TRUE)
    info <- RNetCDF::var.inq.nc(nc, variable)
    # RNetCDF reports dimensions and chunk sizes in reverse order of `ncdump`
    list(
      dims = rev(
        vapply(
          info[["dimids"]],
          function(id) RNetCDF::dim.inq.nc(nc, id)[["name"]],
          FUN.VALUE = NA_character_
        )
      ),
      chunksizes = rev(info[["chunksizes"]])
    )
  }

  isContiguous <- identical(storage, "contiguous")
  dims <- getInfo()[["dims"]]

  chunks <- if (!isContiguous) {
    as.integer(strsplit(storage, split = ";", fixed = TRUE)[[1L]])
  }
  stopifnot(isContiguous || length(chunks) == length(dims))

  fname_tmp <- paste0(filename, ".tmp")

  res <- if (isContiguous) {
    # -d0 = no compression (nccopy then stores variables contiguously);
    # `ncks --cnk_plc=uck` leaves variables chunked
    system2(
      command = "nccopy",
      args = paste("-d0", shQuote(filename), shQuote(fname_tmp))
    )
  } else {
    # -O = overwrite output
    # -h = do not write to the history global attribute
    # --cnk_min = chunk also small variables (default leaves them contiguous)
    # `nccopy -c` keeps existing chunks
    system2(
      command = "ncks",
      args = paste(
        "-O -h --cnk_plc=all --cnk_map=dmn --cnk_min=1",
        paste("--cnk_dmn", paste(dims, chunks, sep = ","), collapse = " "),
        shQuote(filename),
        shQuote(fname_tmp)
      )
    )
  }
  stopifnot(res == 0L, file.rename(from = fname_tmp, to = filename))

  # A wrong storage layout would silently invalidate the test
  hasChunks <- getInfo()[["chunksizes"]]
  stopifnot(
    if (isContiguous) {
      is.null(hasChunks)
    } else {
      isTRUE(all.equal(as.integer(hasChunks), chunks))
    }
  )

  invisible(TRUE)
}

#' Copy a directory
#'
#' The directory `from` is copied into a temporary directory inside
#' `dirname(to)` (i.e., on the same file system, which `file.rename()`
#' requires) and then renamed to `to`; thus, a directory in `dirname(to)`
#' with the same basename as `from` is neither used nor modified.
#'
#' @param from Path to an existing directory.
#' @param to Path of the copy; it must not exist, but its parent must exist.
#'
#' @return A logical value: `TRUE` if `to` exists after copying.
copyDir <- function(from, to) {
  stopifnot(dir.exists(from), dir.exists(dirname(to)), !file.exists(to))

  tmp <- tempfile(pattern = "copyDir_", tmpdir = dirname(to))
  dir.create(tmp)
  on.exit(unlink(tmp, recursive = TRUE), add = TRUE)

  file.copy(
    from = from,
    to = tmp,
    overwrite = FALSE,
    recursive = TRUE,
    copy.mode = TRUE,
    copy.date = TRUE
  )

  file.rename(
    from = file.path(tmp, basename(from)),
    to = to
  )

  dir.exists(to)
}

# Prepended numbers are interpreted as prefixed units if there is no space
#' @examples
#' makePrefixedUnit("g g-1")
#' makePrefixedUnit("100 g g-1")
#'
makePrefixedUnit <- function(unit) {
  if (
    grepl(" ", unit, fixed = TRUE) &&
      !anyNA(suppressWarnings(as.integer(substr(unit, 1L, 1L))))
  ) {
    # remove first space (between number and unit)
    sub(" ", "", unit, fixed = TRUE)
  } else {
    unit
  }
}

convertUnits <- function(x, hasUnits = "1", newUnits = "1") {
  if (!identical(hasUnits, newUnits)) {
    stopifnot(requireNamespace("units"))

    units(x) <- units::as_units(makePrefixedUnit(hasUnits)) # set current units
    units(x) <- units::as_units(makePrefixedUnit(newUnits)) # transform
    x <- units::drop_units(x)
  }

  x
}


#' Convert variables of type `NC_FLOAT` of a netCDF to type `NC_DOUBLE`
#'
#' The conversion is exact (every single-precision value is a
#' double-precision value) and values are copied without any conversion of
#' missing values. Attributes of type `NC_FLOAT` that describe values of a
#' converted variable (e.g., `_FillValue`) are converted as well.
#' Dimensions, other variables and attributes, chunking, and compression
#' are copied. Groups and user-defined types are not supported.
#'
#' @param filename File name of a netCDF; the file is replaced
#'   if it contains at least one variable of type `NC_FLOAT`.
#'
#' @return A logical value: `TRUE` if the file was converted.
convertFloatToDoubleNC <- function(filename) {
  stopifnot(requireNamespace("RNetCDF"))

  valueAtts <- c(
    "_FillValue",
    "missing_value",
    "valid_min",
    "valid_max",
    "valid_range",
    "actual_range"
  )

  fnameTmp <- paste0(filename, ".tmp")

  doConvert <- function() {
    ncin <- RNetCDF::open.nc(filename)
    on.exit(RNetCDF::close.nc(ncin), add = TRUE)

    inq <- RNetCDF::file.inq.nc(ncin)

    varInfo <- lapply(
      seq_len(inq[["nvars"]]) - 1L,
      function(i) {
        RNetCDF::var.inq.nc(ncin, i)
      }
    )

    isFloat <- vapply(
      varInfo,
      function(v) identical(v[["type"]], "NC_FLOAT"),
      FUN.VALUE = NA
    )

    if (!any(isFloat)) {
      return(FALSE)
    }

    isNC4 <- identical(inq[["format"]], "netcdf4")

    ncout <- RNetCDF::create.nc(
      fnameTmp,
      clobber = TRUE,
      format = inq[["format"]]
    )
    on.exit(RNetCDF::close.nc(ncout), add = TRUE)

    copyAttributes <- function(variable, natts, convertFloat = FALSE) {
      for (ka in seq_len(natts) - 1L) {
        att <- RNetCDF::att.inq.nc(ncin, variable, ka)
        RNetCDF::att.put.nc(
          ncout,
          variable = variable,
          name = att[["name"]],
          type = if (
            convertFloat &&
              identical(att[["type"]], "NC_FLOAT") &&
              att[["name"]] %in% valueAtts
          ) {
            "NC_DOUBLE"
          } else {
            att[["type"]]
          },
          value = RNetCDF::att.get.nc(ncin, variable, ka)
        )
      }
    }

    #--- Global attributes
    copyAttributes("NC_GLOBAL", inq[["ngatts"]])

    #--- Dimensions
    dimInfo <- lapply(
      seq_len(inq[["ndims"]]) - 1L,
      function(i) {
        RNetCDF::dim.inq.nc(ncin, i)
      }
    )
    dimNames <- vapply(dimInfo, `[[`, "name", FUN.VALUE = NA_character_)
    dimLengths <- vapply(dimInfo, `[[`, "length", FUN.VALUE = NA_real_)
    dimIDs <- vapply(dimInfo, `[[`, "id", FUN.VALUE = NA_integer_)

    for (di in dimInfo) {
      RNetCDF::dim.def.nc(
        ncout,
        dimname = di[["name"]],
        dimlength = di[["length"]],
        unlim = di[["unlim"]]
      )
    }

    #--- Variables: definitions and attributes
    for (k in seq_along(varInfo)) {
      varInf <- varInfo[[k]]
      ids <- match(varInf[["dimids"]], dimIDs)
      hasChunks <- isNC4 &&
        varInf[["ndims"]] > 0L &&
        !is.null(varInf[["chunksizes"]])

      RNetCDF::var.def.nc(
        ncout,
        varname = varInf[["name"]],
        vartype = if (isFloat[[k]]) "NC_DOUBLE" else varInf[["type"]],
        dimensions = if (varInf[["ndims"]] > 0L) dimNames[ids] else NA,
        chunking = if (isNC4 && varInf[["ndims"]] > 0L) hasChunks else NA,
        chunksizes = if (hasChunks) varInf[["chunksizes"]],
        deflate = if (hasChunks) varInf[["deflate"]] else NA,
        shuffle = hasChunks && isTRUE(varInf[["shuffle"]])
      )

      copyAttributes(
        varInf[["name"]],
        varInf[["natts"]],
        convertFloat = isFloat[[k]]
      )
    }

    #--- Variables: values (without conversion of missing values)
    for (k in seq_along(varInfo)) {
      varInf <- varInfo[[k]]
      isChar <- identical(varInf[["type"]], "NC_CHAR")

      if (varInf[["ndims"]] == 0L) {
        RNetCDF::var.put.nc(
          ncout,
          variable = varInf[["name"]],
          data = RNetCDF::var.get.nc(
            ncin,
            varInf[["name"]],
            rawchar = isChar,
            na.mode = 3L
          ),
          na.mode = 3L
        )
      } else {
        counts <- dimLengths[match(varInf[["dimids"]], dimIDs)]

        if (all(counts > 0L)) {
          RNetCDF::var.put.nc(
            ncout,
            variable = varInf[["name"]],
            data = RNetCDF::var.get.nc(
              ncin,
              varInf[["name"]],
              collapse = FALSE,
              rawchar = isChar,
              na.mode = 3L
            ),
            start = rep(1L, length(counts)),
            count = counts,
            na.mode = 3L
          )
        }
      }
    }

    TRUE
  }

  isConverted <- doConvert()

  if (isConverted) {
    stopifnot(file.rename(from = fnameTmp, to = filename))
  }

  isConverted
}


#' Convert netCDF inputs of type `NC_FLOAT` of a simulation run to `NC_DOUBLE`
#'
#' @param path Path to a simulation run (with netCDF inputs in `"Input_nc/"`).
#'
#' @return A logical value: `TRUE` if at least one netCDF was converted.
#'
#' @seealso [convertFloatToDoubleNC()]
convertFloatInputsToDouble <- function(path) {
  fnames <- list.files(
    path = file.path(path, "Input_nc"),
    pattern = "\\.nc$",
    recursive = TRUE,
    full.names = TRUE
  )

  res <- vapply(fnames, convertFloatToDoubleNC, FUN.VALUE = NA)

  any(res)
}


replaceOldNames <- function(x, newNames, oldNames) {
  ids <- match(x, oldNames, nomatch = 0L)
  x[ids > 0L] <- newNames[ids]
  x
}

appendToMessage <- function(hasMsg, newMsg) {
  if (isTRUE(nzchar(hasMsg, keepNA = TRUE))) {
    if (isTRUE(nzchar(newMsg, keepNA = TRUE))) {
      paste(hasMsg, newMsg, sep = " -- ")
    } else {
      hasMsg
    }
  } else {
    newMsg
  }
}

#' Arbitrarily chosen value to test feature to end simulation on any day of year
valueEarlyEndDate <- function() c(year = 2010L, doy = 25L)

#' Spin-up parameters of reference runs and testRuns with spin-up
#'
#' Used by the scripts that create reference runs (script 00) and testRuns
#' (script 01) so that their spin-up settings agree.
#' A scope of several years samples spin-up years from several weather files
#' of testRuns with weather in files of several years; with seed 11 (default of
#' `SpinupSeed`), a duration of 3 years includes a year after the first file
#' of 3-year files that start in 1979 (a duration of 2 years does not).
#'
#' @return A named list of values by tag of `domain.in`.
getSpinupParam <- function() {
  list(SpinupScope = 5L, SpinupDuration = 3L)
}


#--- * Modified test weather ------

#' Days with missing air temperature of test weather
#'
#' Used by the scripts that create reference runs (script 00) and testRuns
#' (script 01) so that their weather agrees.
#' Each day lies after the first year of the example weather (1980) and the
#' same day of the previous year has valid air temperature; thus, a stale
#' mean air temperature from the previous year would go undetected.
#'
#' @return A data frame with columns "Year", "DOY", and "variable"
#'   (column name of the missing variable).
getMissingTempDays <- function() {
  data.frame(
    Year = c(1981L, 1985L, 1985L, 1985L, 1990L),
    DOY = c(196L, 100L, 101L, 102L, 200L),
    variable = c("Tmax_C", "Tmax_C", "Tmax_C", "Tmin_C", "Tmin_C")
  )
}

#' Create test weather from the example weather
#'
#' Used by the scripts that create reference runs (script 00) and testRuns
#' (script 01) so that their weather agrees.
#'
#' @param x A data frame of daily weather with columns "Year", "DOY",
#'   "Tmax_C", "Tmin_C", "PPT_cm", and "rHavg_pct" in a standard calendar
#'   (see `rSOILWAT2::dbW_weatherData_to_dataframe()`).
#' @param dailyHumidity A character string: "no" (no daily humidity),
#'   "hurs" (daily relative humidity [%]), or "huss" (daily specific
#'   humidity [g kg-1]).
#' @param missingTemp A character string: "yes" sets air temperature on the
#'   days of `getMissingTempDays()` to missing (`NA`), "no" does not.
#' @param elevation A numeric value. Site elevation [m a.s.l.];
#'   required if `dailyHumidity` is "huss".
#' @param nDigits An integer value. Number of digits of humidity values.
#'
#' @return `x` with a column "hurs" or "huss" if requested by
#'   `dailyHumidity`, and with missing air temperature if requested by
#'   `missingTemp`.
#'
#' @section Details:
#'   * Relative humidity is the daily relative humidity of the example
#'     weather (`x[["rHavg_pct"]]`).
#'   * Specific humidity is calculated from that relative humidity and from
#'     mean daily air temperature (before air temperature is set to missing)
#'     with saturation vapor pressure of Tetens (1930), atmospheric pressure
#'     from elevation (Allen et al. 1998, eq. 7), and
#'     `q = 0.622 e / (p - 0.378 e)`; values are plausible but need not
#'     agree with those of SOILWAT2.
createTestWeather <- function(
  x,
  dailyHumidity = c("no", "hurs", "huss"),
  missingTemp = c("no", "yes"),
  elevation = NULL,
  nDigits = 4L
) {
  dailyHumidity <- match.arg(dailyHumidity)
  missingTemp <- match.arg(missingTemp)

  vars <- c("Year", "DOY", "Tmax_C", "Tmin_C", "PPT_cm", "rHavg_pct")
  stopifnot(
    vars %in% colnames(x),
    !anyNA(x[, vars, drop = FALSE])
  )

  if (identical(dailyHumidity, "hurs")) {
    x[["hurs"]] <- round(x[["rHavg_pct"]], digits = nDigits)
  }

  if (identical(dailyHumidity, "huss")) {
    stopifnot(is.finite(elevation))
    tavg <- (x[["Tmax_C"]] + x[["Tmin_C"]]) / 2.0
    # Saturation vapor pressure [kPa]
    svp <- 0.6108 * exp(17.27 * tavg / (tavg + 237.3))
    # Actual vapor pressure [kPa]
    vp <- x[["rHavg_pct"]] / 100.0 * svp
    # Atmospheric pressure [kPa]
    pressure <- 101.3 * ((293.0 - 0.0065 * elevation) / 293.0)^5.26
    # Specific humidity [g kg-1]
    x[["huss"]] <- round(
      1000.0 * 0.622 * vp / (pressure - 0.378 * vp),
      digits = nDigits
    )
  }

  if (identical(missingTemp, "yes")) {
    mdays <- getMissingTempDays()
    for (k in seq_len(nrow(mdays))) {
      ids <- which(
        x[["Year"]] == mdays[k, "Year"] & x[["DOY"]] == mdays[k, "DOY"]
      )
      stopifnot(length(ids) == 1L)
      x[ids, mdays[k, "variable"]] <- NA
    }
  }

  x
}

#' Write test weather as SOILWAT2 daily weather text files
#'
#' @param x A data frame as returned by `createTestWeather()`.
#' @param path A character string. Path to the folder of the weather files.
#' @param prefix A character string. Prefix of the weather file names
#'   (followed by the year).
#'
#' @return Invisibly, the names of the written files.
#'
#' @section Details:
#'   Columns are day of year, maximum and minimum air temperature [C],
#'   precipitation [cm], and, if present, daily relative humidity [%]
#'   ("hurs") or specific humidity [g kg-1] ("huss"), i.e., the order of the
#'   corresponding flags in `weathsetup.in`. Missing values are written as
#'   999 (`SW_MISSING`).
writeTestWeatherTxt <- function(x, path, prefix = "weath") {
  varsHumidity <- intersect(c("hurs", "huss"), colnames(x))
  stopifnot(length(varsHumidity) <= 1L)
  vars <- c("DOY", "Tmax_C", "Tmin_C", "PPT_cm", varsHumidity)

  years <- unique(x[["Year"]])
  fnames <- file.path(path, paste0(prefix, ".", years))

  for (k in seq_along(years)) {
    xy <- x[x[["Year"]] == years[[k]], vars, drop = FALSE]
    xy[] <- lapply(
      xy,
      function(v) {
        res <- as.character(v)
        res[is.na(v)] <- "999"
        res
      }
    )
    writeLines(
      c(
        paste0("#", paste(vars, collapse = "\t")),
        apply(xy, MARGIN = 1L, FUN = paste, collapse = "\t")
      ),
      con = fnames[[k]]
    )
  }

  invisible(fnames)
}

#' Replace mean monthly values of a variable in `climate.in`
#'
#' @param filename A character string. Path to `climate.in`.
#' @param tag A character string. Regular expression that matches the comment
#'   line above the values.
#' @param values A numeric vector of twelve monthly values.
setTxtClimate <- function(filename, tag, values) {
  stopifnot(length(values) == 12L)
  fin <- readLines(filename)
  idLine <- grep(pattern = tag, x = fin)
  stopifnot(length(idLine) == 1L, idLine < length(fin))
  fin[[idLine + 1L]] <- paste(values, collapse = "\t")
  writeLines(fin, con = filename)
}


#--- * SOILWAT2-related functions ------

copySW2Example <- function(from, to) {
  stopifnot(dir.exists(from))
  dir.create(to, showWarnings = FALSE, recursive = TRUE)

  # Copy "files.in"
  file.copy(from = file.path(from, "files.in"), to = to)

  # Copy "Input/"
  res <- copyDir(from = file.path(from, "Input"), to = file.path(to, "Input"))

  # Copy "Input_nc/"
  res <-
    res &&
    copyDir(from = file.path(from, "Input_nc"), to = file.path(to, "Input_nc"))

  # Exclude all *.nc
  tmp <- list.files(
    path = file.path(to, "Input_nc"),
    pattern = "*.nc$",
    full.names = TRUE,
    recursive = TRUE
  ) |>
    unlink()

  res && as.logical(tmp[[1L]] == 0L)
}

#' @param classic Logical value.
#'
#' @section Classic vs. non-classic files:
#'   * classic file lines: "value   # comment" where tag matches in the comment
#'   * non-classic file line: "tag value  # comment" where tag matches tag
setTxtInput <- function(filename, tag, value, classic = FALSE) {
  value <- paste(value, collapse = " ")
  # suppress warnings about incomplete final lines
  fin <- suppressWarnings(readLines(filename))
  idLine <- grep(
    pattern = if (isTRUE(classic)) tag else paste0("^", tag, " "),
    x = fin,
    ignore.case = TRUE
  )
  stopifnot(length(idLine) == 1L, idLine > 0L, idLine <= length(fin))
  posComment <- regexpr("#", text = fin[[idLine]], fixed = TRUE)
  res <- if (isTRUE(classic)) as.character(value) else paste(tag, value)
  fin[[idLine]] <- if (posComment > 0L) {
    paste0(
      res,
      strrep(" ", max(1L, posComment - 1L - nchar(res))),
      substr(fin[[idLine]], start = posComment, stop = 1000L)
    )
  } else {
    res
  }
  writeLines(fin, con = filename)
}


getCRSParam <- function(wkt, param) {
  stopifnot(requireNamespace("sf"))
  wkt <- if (inherits(wkt, "crs")) wkt$Wkt else as.character(wkt)
  ptxts <- gregexec('PARAMETER\\[[a-zA-Z0-9\\",_.-]+\\]', text = wkt)
  res <- regmatches(wkt, m = ptxts)[[1L]][1L, ]
  ids <- grep(param, x = res, fixed = TRUE)
  vapply(
    strsplit(gsub("]", "", res[ids], fixed = TRUE), split = ",", fixed = TRUE),
    function(x) as.numeric(x[[2L]]),
    FUN.VALUE = NA_real_
  )
}

readTSV <- function(filename) {
  utils::read.delim(
    file = filename,
    colClasses = "character",
    check.names = FALSE,
    blank.lines.skip = FALSE
  )
}

writeTSV <- function(x, filename) {
  # Preserve empty lines
  fcon <- file()
  on.exit(close(fcon))

  utils::write.table(
    x,
    file = fcon,
    sep = "\t",
    quote = FALSE,
    row.names = FALSE
  )
  xtmp <- readLines(fcon)
  ids <- which(xtmp == strrep("\t", times = ncol(x) - 1L))
  xtmp[ids] <- ""

  writeLines(xtmp, con = filename)
}


setNCOutputTSV <- function(
  filename,
  outkeys,
  sw2vars = NULL,
  values = NULL
) {
  x <- readTSV(filename)

  if (is.null(sw2vars)) {
    outkeys0 <- outkeys
    tmp0 <- outkeys
    tmp1 <- x[["SW2 output group"]]
    ids <- match(tmp1, tmp0, nomatch = 0L)

    outkeys <- outkeys0[ids]
    sw2vars <- x[["SW2 variable"]][ids > 0L]
  }

  stopifnot(identical(length(outkeys), length(sw2vars)))

  for (k in seq_along(outkeys)) {
    tmp <- x[["SW2 output group"]] %in%
      outkeys[[k]] &
      x[["SW2 variable"]] %in% sw2vars[[k]]
    idrow <- which(tmp)

    if (length(idrow) != 1L) {
      stop(
        "Could not identify row in nc-outputs.tsv: ",
        "k = ",
        k,
        ", outkey = ",
        outkeys[[k]],
        ", sw2var = ",
        sw2vars[[k]]
      )
    }

    for (kv in seq_along(values)) {
      x[[names(values)[[kv]]]][[idrow]] <- values[[kv]]
    }
  }

  writeTSV(x, filename)
}

toggleNCInputTSV <- function(
  filename,
  inkeys = "all",
  sw2vars = NULL,
  ncFileNames = NULL,
  value = c(1L, 0L),
  extraCheck = NULL
) {
  stopifnot(value %in% c(1L, 0L))

  x <- readTSV(filename)

  inuse <- if (identical(inkeys, "all")) {
    nzchar(x[["SW2 input group"]], keepNA = TRUE)
  } else {
    tmp <- x[["SW2 input group"]] %in% inkeys
    if (!is.null(sw2vars)) {
      tmp <- tmp & x[["SW2 variable"]] %in% sw2vars
    }
    if (!is.null(ncFileNames)) {
      tmp <- tmp & basename(x[["ncFileName"]]) %in% basename(ncFileNames)
    }
    tmp
  }

  incheck <- if (
    !is.null(extraCheck) && all(c("cn", "pattern") %in% names(extraCheck))
  ) {
    grepl(pattern = extraCheck[["pattern"]], x = x[[extraCheck[["cn"]]]])
  } else {
    rep(TRUE, nrow(x))
  }

  hasvalue <- inuse & incheck & nzchar(x[["Do nc-input?"]])
  x[["Do nc-input?"]][hasvalue] <- value[[1L]]

  writeTSV(x, filename)
}

setNCInputTSV <- function(
  filename,
  testrun,
  inkeys,
  sw2vars = NULL,
  ncFileNames = NULL,
  values = NULL,
  list_xyvars = list(),
  list_crs = list()
) {
  x <- readTSV(filename)

  if (is.null(sw2vars)) {
    inkeys0 <- inkeys
    if (is.null(ncFileNames)) {
      tmp0 <- inkeys
      tmp1 <- x[["SW2 input group"]]
    } else {
      tmp0 <- paste(inkeys, basename(ncFileNames), sep = "-")
      tmp1 <- paste(
        x[["SW2 input group"]],
        basename(x[["ncFileName"]]),
        sep = "-"
      )
    }
    ids <- match(tmp1, tmp0, nomatch = 0L)

    inkeys <- inkeys0[ids]
    sw2vars <- x[["SW2 variable"]][ids > 0L]
    ncFileNames <- x[["ncFileName"]][ids > 0L]
  }

  stopifnot(
    identical(length(inkeys), length(sw2vars)),
    is.null(ncFileNames) || identical(length(inkeys), length(ncFileNames))
  )

  kcrs <- testrun[["domainCRS"]]

  values_default <- list(
    ncDomainType = testrun[["domainType"]],
    ncSiteName = list_xyvars[["site"]],
    ncCRSName = paste0("crs_", substr(kcrs, 1L, 4L), "sc"),
    ncCRSGridMappingName = list_crs[[kcrs]][["grid_mapping_name"]],
    ncXAxisName = list_xyvars[[kcrs]][[1L]],
    ncYAxisName = list_xyvars[[kcrs]][[2L]]
  )

  ids <- setdiff(names(values_default), names(values))
  values <- c(values_default[ids], values)

  for (k in seq_along(inkeys)) {
    tmp <- x[["SW2 input group"]] %in%
      inkeys[[k]] &
      x[["SW2 variable"]] %in% sw2vars[[k]]
    if (!is.null(ncFileNames)) {
      tmp <- tmp & x[["ncFileName"]] %in% ncFileNames[[k]]
    }
    idrow <- which(tmp)

    if (length(idrow) != 1L) {
      stop(
        "Could not identify row in nc-inputs.tsv: ",
        "k = ",
        k,
        ", inkey = ",
        inkeys[[k]],
        ", sw2var = ",
        sw2vars[[k]],
        if (!is.null(ncFileNames)) paste0(", ncFileName = ", ncFileNames[[k]])
      )
    }

    for (kv in seq_along(values)) {
      x[[names(values)[[kv]]]][[idrow]] <- values[[kv]]
    }
  }

  writeTSV(x, filename)
}

modifyNCUnitsTSV <- function(
  filename,
  unitsOfSOILWAT2ExampleInputs,
  adjustUnits = list(
    c(inkey = "inTopo", sw2var = "elevation", newUnit = "km"),
    c(inkey = "inWeather", sw2var = "temp_max", newUnit = "K"),
    c(inkey = "inClimate", sw2var = "r_humidity", newUnit = "1"),
    c(
      inkey = "inSoil",
      sw2var = "fractionVolBulk_gravel",
      newUnit = "0.01 cm3 cm-3"
    ),
    c(inkey = "inVeg", sw2var = "<veg>.litter", newUnit = "kg m-2"),
    c(inkey = "inVeg", sw2var = "shrub.biomass", newUnit = "kg m-2"),
    c(inkey = "inSite", sw2var = "Tsoil_constant", newUnit = "degF")
  )
) {
  x <- readTSV(filename)

  vars <- c(
    "SW2 input group",
    "SW2 variable",
    "SW2 units",
    "ncVarName",
    "ncVarUnits"
  )

  #--- Set units used SOILWA2 example inputs
  ids1 <- apply(x[, vars[1L:2L], drop = FALSE], 1L, paste, collapse = "-")
  has2 <- which(
    apply(unitsOfSOILWAT2ExampleInputs, 1L, function(x) any(nzchar(x)))
  )
  ids2 <- apply(
    unitsOfSOILWAT2ExampleInputs[has2, vars[1L:2L], drop = FALSE],
    MARGIN = 1L,
    FUN = paste,
    collapse = "-"
  )

  ids <- match(ids1, ids2, nomatch = 0L)
  x[ids > 0L, "ncVarUnits"] <-
    unitsOfSOILWAT2ExampleInputs[has2[ids], "inputUnits"]

  #--- Adjust units as requested for ncTestRuns
  res <- x[, vars, drop = FALSE]
  res[["ncVarUnitsModified"]] <- res[["ncVarUnits"]]

  for (k in seq_along(adjustUnits)) {
    idrow <- which(
      x[["SW2 input group"]] %in%
        adjustUnits[[k]][["inkey"]] &
        x[["SW2 variable"]] %in% adjustUnits[[k]][["sw2var"]]
    )

    if (length(idrow) != 1L) {
      stop(
        "Could not identify row in nc-inputs.tsv: ",
        "k = ",
        k,
        ", inkey = ",
        adjustUnits[[k]][["inkey"]],
        ", sw2var = ",
        adjustUnits[[k]][["sw2var"]]
      )
    }

    x[idrow, "ncVarUnits"] <- adjustUnits[[k]][["newUnit"]]
    res[idrow, "ncVarUnitsModified"] <- adjustUnits[[k]][["newUnit"]]
  }

  writeTSV(x, filename)

  res
}

getModifiedNCUnits <- function(x, inkey, ncvar) {
  idrow <- which(
    x[["SW2 input group"]] %in% inkey & x[["ncVarName"]] %in% ncvar
  )

  isdups <- duplicated(
    x[idrow, c("ncVarUnits", "ncVarUnitsModified"), drop = FALSE]
  )

  if (any(isdups)) {
    idrow <- idrow[!isdups]
  }

  if (length(idrow) != 1L) {
    stop(
      "Could not identify row in nc-inputs.tsv: ",
      "inkey = ",
      inkey,
      ", ncvar = ",
      ncvar
    )
  }

  as.list(x[idrow, c("ncVarUnits", "ncVarUnitsModified")])
}


detectMPIExecutor <- function() {
  executor <- NULL

  hasSrun <- try(
    system2(command = "command", args = "-v srun > /dev/null 2>&1"),
    silent = TRUE
  )

  if (isTRUE(all.equal(hasSrun, 0L))) {
    executor <- "srun"
  } else {
    hasMpirun <- try(
      system2(command = "command", args = "-v mpirun > /dev/null 2>&1"),
      silent = TRUE
    )
    if (isTRUE(all.equal(hasMpirun, 0L))) {
      executor <- "mpirun"
    }
  }

  executor
}


#' Length of an output week of a SOILWAT2 executable
#'
#' The length of an output week (5 or 7 days) is set at compile time
#' (flag `SW_WEEKDAYS`); SOILWAT2 reports it with option `-v`.
#'
#' @return Number of days per week (integer).
getSW2WeekLength <- function(sw2) {
  res <- system2(command = sw2, args = "-v", stdout = TRUE, stderr = TRUE)

  tmp <- regmatches(
    x = res,
    m = regexec("Output week: cycle of ([0-9]+) days", res)
  ) |>
    lapply(function(x) x[-1L]) |>
    unlist()

  if (length(tmp) != 1L) {
    stop(
      "Failed to determine length of output week of ",
      shQuote(sw2),
      ".",
      call. = FALSE
    )
  }

  as.integer(tmp)
}


getSW2StartDay <- function(filename, variable = "start_day") {
  if (!file.exists(filename)) {
    return(NULL)
  }

  stopifnot(requireNamespace("RNetCDF"))

  xnc <- RNetCDF::open.nc(filename, write = TRUE)
  on.exit(RNetCDF::close.nc(xnc))

  RNetCDF::utcal.nc(
    unitstring = RNetCDF::att.get.nc(xnc, variable, "units"),
    value = RNetCDF::var.get.nc(xnc, variable),
    type = "c"
  )
}


invokeSW2 <- function(
  sw2,
  path_inputs,
  mode = c("nc", "mpi"),
  nTasks = NULL,
  mpiExecutor = NULL,
  renameDomainTemplate = FALSE,
  wallTimeSeconds = NULL,
  simulateCountDays = NULL,
  prepare = FALSE
) {
  mode <- match.arg(mode)
  isMPI <- identical(mode, "mpi")
  if (isMPI) {
    if (is.null(mpiExecutor)) {
      mpiExecutor <- detectMPIExecutor()
    }
    if (!mpiExecutor %in% c("mpirun", "srun")) {
      stop("mpiExecutor ", shQuote(mpiExecutor), " is not implemented.")
    }
  }

  msg <- NULL
  res <- withCallingHandlers(
    tryCatch(
      system2(
        command = if (isMPI) mpiExecutor else sw2,
        args = paste(
          if (isMPI && !is.null(nTasks)) paste("-n", nTasks),
          if (isMPI) paste0("./", sw2),
          "-d",
          path_inputs,
          "-f files.in",
          if (isTRUE(renameDomainTemplate)) "-r",
          if (isTRUE(is.finite(wallTimeSeconds))) paste("-t", wallTimeSeconds),
          if (isTRUE(prepare)) "-p",
          if (isTRUE(is.finite(simulateCountDays))) {
            paste("-s", simulateCountDays)
          }
        ),
        stdout = TRUE,
        stderr = TRUE
      ),
      error = function(e) {
        msg <<- c(msg, conditionMessage(e))
        NULL
      }
    ),
    warning = function(w) {
      msg <<- c(msg, conditionMessage(w))
      invokeRestart("muffleWarning")
    }
  )

  list(res, msg = msg)
}

#' Read regular expressions of expected log messages
#'
#' @param filename File name with one regular expression per line.
#'
#' @return A character vector (without empty lines);
#' of length zero if the file does not exist.
readLogExclusionPatterns <- function(filename) {
  res <- if (file.exists(filename)) readLines(filename) else character(0L)
  res[nzchar(trimws(res))] # an empty pattern would match every message
}

#' Read messages from the log files of a SOILWAT2 run
#'
#' Log files are "logfile.log" and, in mpi mode, "rank_*_logfile.log".
#'
#' @param path_run Path to the simulation run, i.e., the parent of "logs".
#' @param exclusionPatterns Regular expressions (character vector);
#' lines that match any of them are removed.
#'
#' @return A character vector with the remaining lines of all log files;
#' of length zero if there are none.
readLogMessages <- function(path_run, exclusionPatterns = NULL) {
  res <- list.files(
    path = file.path(path_run, "logs"),
    pattern = "logfile.log",
    full.names = TRUE
  ) |>
    lapply(readLines) |>
    unlist() |>
    as.character()

  for (pattern in exclusionPatterns) {
    res <- grep(pattern, x = res, value = TRUE, invert = TRUE)
  }

  res
}

#' Check if a reference run is complete
#'
#' @param path_run Path to the reference run.
#' @param expectFailure A logical value. Is SOILWAT2 expected to fail?
#'
#' @return A logical value: `TRUE` if the run produced output netCDFs and did
#' not log any error or, if `expectFailure`, if the run logged an error.
isReferenceComplete <- function(path_run, expectFailure = FALSE) {
  hasError <- any(
    grepl("ERROR:", x = readLogMessages(path_run), fixed = TRUE)
  )

  if (expectFailure) {
    return(hasError)
  }

  fnames <- list.files(
    path = file.path(path_run, "Output"),
    pattern = "\\.nc$"
  )

  length(fnames) > 0L && !hasError
}

#' Start the simulation but stop before the simulation end date;
#' then, restart simulation from cache file until the end date.
#' @noRd
runSW2WithRestart <- function(
  sw2,
  path_inputs,
  mode = c("nc", "mpi"),
  nTasks = NULL,
  mpiExecutor = NULL,
  renameDomainTemplate = FALSE,
  simulateCountDays = NULL
) {
  # First step: prepare files
  res1 <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor,
    renameDomainTemplate = renameDomainTemplate,
    prepare = TRUE
  )

  progressMade1 <- getSW2StartDay(
    filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
  )

  # Second step: first batch of time steps and stop
  res2 <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor,
    simulateCountDays = simulateCountDays
  )

  progressMade2 <- getSW2StartDay(
    filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
  )

  # Third step: re-start simulation and complete
  res3 <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor
  )

  # Expected value: NULL (i.e., cache file removed after completed simulation)
  progressMade3 <- getSW2StartDay(
    filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
  )

  # Determine outcome of start, stop, restart
  isGood <- all(
    !is.null(progressMade1),
    !is.null(progressMade2),
    is.null(progressMade3),
    progressMade1 < progressMade2
  )
  res <- if (isTRUE(isGood)) {
    list(
      c(res1[[1L]], res2[[1L]], res3[[1L]]),
      msg = appendToMessage(res1[["msg"]], res2[["msg"]]) |>
        appendToMessage(res3[["msg"]])
    )
  } else if (is.null(progressMade1)) {
    list(NULL, msg = "Error: no progress status after preparing files.")
  } else if (is.null(progressMade2)) {
    list(NULL, msg = "Error: no progress status after partial run.")
  } else if (!is.null(progressMade3)) {
    list(NULL, msg = "Error: restart may not have completed.")
  } else if (progressMade1 == progressMade2) {
    list(NULL, msg = "Error: simulation made no progress in partial run.")
  } else if (progressMade2 == progressMade3) {
    list(NULL, msg = "Error: simulation made no progress after restart.")
  } else {
    list(NULL, msg = "Error: problem during simulation restart.")
  }
}

#' Length of the time dimension of a netCDF
#' @noRd
getNCTimeLength <- function(filename) {
  stopifnot(requireNamespace("RNetCDF"))

  xnc <- RNetCDF::open.nc(filename)
  on.exit(RNetCDF::close.nc(xnc))

  RNetCDF::dim.inq.nc(xnc, "time")[["length"]]
}

#' Create output files that are only partly extended
#'
#' Reproduces a time extension that was stopped during setup: extend all output
#' files and then put back the previous files of all output keys except
#' `"TEMP"`, the first output key that SOILWAT2 extends. This gives the same
#' state each time; stopping SOILWAT2 with a signal would depend on timing.
#'
#' @param extendFun A function without arguments that extends all output files
#' without simulating any day.
#' @return The value returned by `extendFun()`.
#' @noRd
extendOutputPartly <- function(path_inputs, extendFun) {
  dir_output <- file.path(path_inputs, "Output")
  dir_previous <- file.path(path_inputs, "Output-previous")

  fnames <- list.files(dir_output, pattern = "\\.nc$")
  isExtended <- startsWith(fnames, "TEMP_")
  stopifnot(any(isExtended), !all(isExtended))
  fnamesPrevious <- fnames[!isExtended]

  getTimeLengths <- function() {
    vapply(
      file.path(dir_output, fnames),
      getNCTimeLength,
      FUN.VALUE = NA_real_
    )
  }

  timeLengths1 <- getTimeLengths()

  dir.create(dir_previous)
  on.exit(unlink(dir_previous, recursive = TRUE))
  stopifnot(
    file.copy(
      from = file.path(dir_output, fnamesPrevious),
      to = dir_previous
    )
  )

  res <- extendFun()

  stopifnot(
    file.copy(
      from = file.path(dir_previous, fnamesPrevious),
      to = dir_output,
      overwrite = TRUE
    )
  )

  # Check that only the files of the first output key are extended
  timeLengths2 <- getTimeLengths()
  if (!identical(unname(timeLengths2 > timeLengths1), isExtended)) {
    res[["msg"]] <- appendToMessage(
      res[["msg"]],
      "Error: failed to create partly extended output files."
    )
  }

  res
}

#' Set the simulation end date to a date before the final end date;
#' then, run the simulation to the temporary end date;
#' update the end date to the final date and
#' restart simulation from cache file until the end date.
#'
#' @param extensionType A character string. All types have a final end date of
#' 2010-365; they differ in the temporary end date:
#'   * `"extend0"`: 2010-365, i.e., no extension
#'   * `"extend1"`: 1990-365
#'   * `"extend2"`: 2009-100
#'   * `"extend1interrupted"`: as `"extend1"`, but the extension is stopped
#'     during setup when only some of the output files are extended; then, the
#'     extension is resumed (requires output with unlimited time)
#'   * `"raiseEndTrimmed"`: 1999-045, i.e., the last year of the first 20-year
#'     stride; the end date is raised before the simulation is complete.
#'     SOILWAT2 is expected to fail because output files are trimmed to the
#'     temporary end date.
#'   * `"raiseEndRenamed"`: 1990-365, i.e., an earlier year of the first
#'     20-year stride; the end date is raised before the simulation is complete.
#'     SOILWAT2 is expected to fail because names of trimmed output files
#'     change with the end year and the files with earlier output are not found.
#' @noRd
runSW2WithTimeExtension <- function(
  sw2,
  path_inputs,
  mode = c("nc", "mpi"),
  nTasks = NULL,
  mpiExecutor = NULL,
  renameDomainTemplate = FALSE,
  extensionType = NULL
) {
  implementedExtensionTypes <- c(
    "extend0",
    "extend1",
    "extend2",
    "extend1interrupted",
    "raiseEndTrimmed",
    "raiseEndRenamed"
  )
  if (is.null(extensionType) || !extensionType %in% implementedExtensionTypes) {
    stop(
      "StopExtend type = ",
      shQuote(extensionType),
      " is not implemented.",
      call. = FALSE
    )
  }

  # The end date is raised before the simulation is complete
  isRaisedEarly <- extensionType %in% c("raiseEndTrimmed", "raiseEndRenamed")

  # Specify temporary simulation end date
  fname <- file.path(path_inputs, "Input", "domain.in")
  setTxtInput(
    filename = fname,
    tag = "EndYear",
    value = switch(
      EXPR = extensionType,
      extend0 = 2010L, # temporary = final end date (no extension)
      extend1 = ,
      extend1interrupted = ,
      raiseEndRenamed = 1990L, # during first 20-year stride
      extend2 = 2009L, # during second 20-year stride
      # last year of first 20-year stride: otherwise, names of trimmed output
      # files would change with the end date
      raiseEndTrimmed = 1999L
    )
  )
  # Temporary end date is mid-year
  tmpEndDoy <- switch(
    EXPR = extensionType,
    extend2 = 100L,
    raiseEndTrimmed = 45L
  )
  if (!is.null(tmpEndDoy)) {
    setTxtInput(
      filename = fname,
      tag = "EndDoy",
      value = tmpEndDoy
    )
  }

  # First step: prepare files
  res1 <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor,
    renameDomainTemplate = renameDomainTemplate,
    prepare = TRUE
  )

  progressMade1 <- getSW2StartDay(
    filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
  )

  # Second step: simulate until temporary end date
  # (or stop earlier if the end date is raised for an incomplete simulation)
  res2 <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor,
    simulateCountDays = if (isRaisedEarly) 400L
  )

  progressMade2 <- getSW2StartDay(
    filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
  )

  if (identical(extensionType, "extend0")) {
    # Full simulation: no extension
    res3 <- NULL
    progressMade3 <- Inf
  } else {
    # Update end date to final end date
    setTxtInput(
      filename = fname,
      tag = "EndYear",
      value = 2010L
    )
    if (!is.null(tmpEndDoy)) {
      setTxtInput(
        filename = fname,
        tag = "EndDoy",
        value = 365L
      )
    }

    # Interrupted extension: only some of the output files are extended
    if (identical(extensionType, "extend1interrupted")) {
      resInterrupted <- extendOutputPartly(
        path_inputs = path_inputs,
        extendFun = function() {
          invokeSW2(
            sw2 = sw2,
            path_inputs = path_inputs,
            mode = mode,
            nTasks = nTasks,
            mpiExecutor = mpiExecutor,
            prepare = TRUE
          )
        }
      )
      res2 <- list(
        c(res2[[1L]], resInterrupted[[1L]]),
        msg = appendToMessage(res2[["msg"]], resInterrupted[["msg"]])
      )
    }

    # Third step: re-start simulation and complete
    res3 <- invokeSW2(
      sw2 = sw2,
      path_inputs = path_inputs,
      mode = mode,
      nTasks = nTasks,
      mpiExecutor = mpiExecutor
    )

    # Expected value: not NULL (i.e., cache file removed after completed
    # simulation, but not when time extension is enabled)
    progressMade3 <- getSW2StartDay(
      filename = file.path(path_inputs, "Input_nc", "cached_state.nc")
    )
  }

  # Determine outcome of start, initial stop, restart with time extension
  isGood <- all(
    !is.null(progressMade1),
    !is.null(progressMade2),
    !is.null(progressMade3),
    progressMade1 < progressMade2,
    progressMade2 < progressMade3
  )
  res <- if (isTRUE(isGood)) {
    list(
      c(res1[[1L]], res2[[1L]], res3[[1L]]),
      msg = appendToMessage(res1[["msg"]], res2[["msg"]]) |>
        appendToMessage(res3[["msg"]])
    )
  } else if (is.null(progressMade1)) {
    list(NULL, msg = "Error: no progress status after preparing files.")
  } else if (is.null(progressMade2)) {
    list(NULL, msg = "Error: no progress status after initial run.")
  } else if (is.null(progressMade3)) {
    list(NULL, msg = "Error: no progress status after extended run.")
  } else if (progressMade1 == progressMade2) {
    list(NULL, msg = "Error: simulation made no progress in initial run.")
  } else if (progressMade2 == progressMade3) {
    list(NULL, msg = "Error: simulation made no progress after time extension.")
  } else {
    list(NULL, msg = "Error: problem during simulation with extended end date.")
  }
}

#' Run SOILWAT2
#'
#' @param stopRestart A logical value. Start the simulation but stop before
#' the simulation end date; then, restart simulation from cache file until
#' the end date.
#' @param stopExtend `NULL` or a character string that selects one of the
#' available options to extend simulation end date.
#' If not `NULL`: set the simulation end date to a date before the final
#' end date; then, run the simulation to the temporary end date; update the
#' end date to the final date and restart simulation from cache file until
#' the end date. See `extensionType` of `runSW2WithTimeExtension()`.
#' @noRd
runSW2 <- function(
  sw2,
  path_inputs,
  mode = c("nc", "mpi"),
  nTasks = NULL,
  mpiExecutor = NULL,
  renameDomainTemplate = FALSE,
  stopRestart = FALSE,
  stopRestartAfterDays = 1000L,
  stopExtend = NULL
) {
  res <- NULL

  # SOILWAT2 could handle stopRestart && stopExtend but combination
  # is not (yet) implemented here
  if (isTRUE(stopRestart) && !is.null(stopExtend)) {
    stop(
      "ncTestRun with both stopRestart and stopExtend is not implemented.",
      call. = FALSE
    )
  }

  # Start, stop, & restart
  if (isTRUE(stopRestart)) {
    if (!isTRUE(is.finite(stopRestartAfterDays) && stopRestartAfterDays > 0)) {
      stop(
        "ncTestRun with stopRestart requires a positive number of days ",
        "before stopping.",
        call. = FALSE
      )
    }

    res <- runSW2WithRestart(
      sw2 = sw2,
      path_inputs = path_inputs,
      mode = mode,
      nTasks = nTasks,
      mpiExecutor = mpiExecutor,
      renameDomainTemplate = renameDomainTemplate,
      simulateCountDays = stopRestartAfterDays # less than simulation length
    )
    return(res)
  }

  if (!is.null(stopExtend)) {
    res <- runSW2WithTimeExtension(
      sw2 = sw2,
      path_inputs = path_inputs,
      mode = mode,
      nTasks = nTasks,
      mpiExecutor = mpiExecutor,
      renameDomainTemplate = renameDomainTemplate,
      extensionType = stopExtend
    )
    return(res)
  }

  # Simulation without time limit
  res <- invokeSW2(
    sw2 = sw2,
    path_inputs = path_inputs,
    mode = mode,
    nTasks = nTasks,
    mpiExecutor = mpiExecutor,
    renameDomainTemplate = renameDomainTemplate
  )

  res
}


#--- * Manipulate input netCDFs ------

# 4.3.2. Dimensionless Vertical Coordinate (deprecated)
# The units attribute is not required for dimensionless coordinates. For
# backwards compatibility with COARDS we continue to allow the units attribute
# to take one of the values: level, layer, or sigma_level. These values are not
# recognized by the UDUNITS package, and are considered a deprecated feature in
# the CF standard.

#' examples
#' createTestRunData(
#'   x = 1,
#'   otherValues = -273.15,
#'   dims = c(lon = 3L, lat = 2L),
#'   dimPermutation = c(2L, 1L),
#'   spDims = c(lon = 3L, lat = 2L),
#'   idExampleSite = 5L,
#'   usedUnits = list("degC", "K")
#' )
#'
#' createTestRunData(
#'   x = 1:12,
#'   otherValues = -(12:1),
#'   dims = c(time = 12L, lon = 3L, lat = 2L),
#'   dimPermutation = c(2L, 1L, 3L),
#'   spDims = c(lon = 3L, lat = 2L),
#'   idExampleSite = 5L
#' )
#'
#' createTestRunData(
#'   x = 1:12,
#'   otherValues = -(12:1),
#'   dims = c(time = 12L, site = 6L),
#'   dimPermutation = c(2L, 1L),
#'   spDims = c(site = 6L),
#'   idExampleSite = 5L
#' )
createTestRunData <- function(
  x,
  dims,
  dimPermutation,
  spDims,
  idExampleSite,
  otherValues = NULL,
  usedUnits = list(originalUnits = "1", newUnits = "1")
) {
  nonSpDims <- dims[setdiff(names(dims), names(spDims))]
  nNonSpDims <- length(nonSpDims)
  nSpElements <- prod(spDims)

  stopifnot(
    length(dims) == length(dimPermutation),
    all.equal(spDims, dims[names(spDims)]),
    all.equal(
      spDims,
      dims[length(dims) + seq(from = -length(spDims) + 1L, to = 0L)]
    ),
    nSpElements >= idExampleSite
  )

  if (nNonSpDims == 0L) {
    stopifnot(
      # no dimensions other than spatial
      length(x) == 1L,
      is.null(otherValues) || length(otherValues) == 1L
    )
  } else if (nNonSpDims == 1L) {
    stopifnot(
      identical(length(x), unname(nonSpDims)) || length(x) == 1L,
      is.null(otherValues) ||
        identical(length(otherValues), unname(nonSpDims)) ||
        length(otherValues) == 1L
    )
  } else {
    stopifnot(
      identical(dim(x), unname(nonSpDims)) || length(x) == 1L,
      is.null(otherValues) ||
        identical(dim(otherValues), unname(nonSpDims)) ||
        length(otherValues) == 1L
    )
  }

  res <- array(data = if (is.null(otherValues)) x else otherValues, dim = dims)

  if (nSpElements > 0L) {
    # Identify example site/gridcell
    xthk <- array(dim = spDims)
    xthk[seq_len(nSpElements)[idExampleSite][[1L]]] <- 1L
    ix <- which(xthk == 1L, arr.ind = TRUE)
    ithk <- if (nNonSpDims == 0L) {
      ix
    } else {
      cbind(
        # Indices for all values of non-spatial dimension
        expand.grid(lapply(nonSpDims, seq_len)) |> data.matrix(),
        # Repeat spatial index of example site/gridcell
        ix[rep(1L, prod(nonSpDims)), , drop = FALSE]
      )
    }

    # Add specific values for example site/gridcell
    res[ithk] <- x
  }

  # Permutate order of dimensions
  res <- aperm(res, perm = dimPermutation)

  # Adjust units
  if (!is.null(usedUnits)) {
    res <- convertUnits(
      res,
      hasUnits = usedUnits[[1L]],
      newUnits = usedUnits[[2L]]
    )
  }

  res
}


#' @param nMinSoilLayers An integer value. Minimum number of soil layers at a
#' site (grid cell). Note: this should be at least 3 if the vegetation
#' establishment output is activated (with default parameters).
createTestRunSoils <- function(
  soilData,
  dims,
  dimPermutation,
  idExampleSite,
  nSoilLayersExampleSite,
  nMinSoilLayers = 3L,
  type = c("standard", "variableSoilLayerNumber", "variableSoilLayerThickness"),
  mixNonExampleSiteValues = FALSE,
  usedUnits = list(originalUnits = "1", newUnits = "1"),
  seed = 127L
) {
  type <- match.arg(type)
  mixNonExampleSiteValues <- isTRUE(mixNonExampleSiteValues[[1L]])

  nSpElements <- prod(dims[-1L])
  stopifnot(
    length(dims) == length(dimPermutation),
    length(soilData) == dims[[1L]],
    length(soilData) >= nSoilLayersExampleSite,
    nSpElements >= idExampleSite,
    identical(names(dims)[[1L]], "vertical")
  )

  xIDs <- array(data = seq_len(nSpElements), dim = dims[-1L])

  # Determine number of soil layers for each site/gridcell
  # Initialize array to nMinSoilLayers
  xNSoilLayers <- array(data = as.integer(nMinSoilLayers), dim = dims[-1L])

  # Set default number of layers for example site
  xNSoilLayers[idExampleSite] <- nSoilLayersExampleSite

  if (nSpElements > 1L) {
    # We need more than the example site to vary soils
    idSites <- seq_len(nSpElements)[-idExampleSite]
    # Set maximum number of layers for first non-example site
    xNSoilLayers[idSites[[1L]]] <- length(soilData)
  }

  # Create data structure and fill with values depending on number of layers
  x <- array(data = NA_real_, dim = dims)

  if (mixNonExampleSiteValues) {
    set.seed(seed)
  }

  for (k in seq_len(prod(dims[-1L]))) {
    ks <- seq_len(xNSoilLayers[k])
    mids <- data.frame(which(xIDs == k, arr.ind = TRUE))
    mids[["ids"]] <- apply(mids, 1L, paste, collapse = "-")
    kids <- merge(
      expand.grid(c(list(vertical = ks), mids["ids"])),
      mids
    )[, -1L]
    x[data.matrix(kids)] <- if (mixNonExampleSiteValues && k != idExampleSite) {
      soilData[ks[sample.int(length(ks))]]
    } else {
      soilData[ks]
    }
  }

  # Permutate order of dimensions
  x <- aperm(x, perm = dimPermutation)

  # Adjust units
  if (!is.null(usedUnits)) {
    x <- convertUnits(
      x,
      hasUnits = usedUnits[[1L]],
      newUnits = usedUnits[[2L]]
    )
  }

  x
}


# Vary soil layer thickness of the first non-example site
varySoilThicknessArray <- function(hzthkArray, dims, idExampleSite) {
  spDims <- dims[-1L]
  nSpElements <- prod(spDims)

  if (nSpElements > 0L) {
    # Identify first non-example site/gridcell
    xthk <- array(dim = spDims)
    xthk[seq_len(nSpElements)[-idExampleSite][[1L]]] <- 1L
    ithk <- cbind(
      seq_len(dims[[1L]]),
      which(xthk == 1L, arr.ind = TRUE)[rep(1L, dims[[1L]]), ]
    )
    hzthkArray[ithk] <- 2.0 * hzthkArray[ithk] # double thickness
  }

  hzthkArray
}

calcDepthArrayFromThickness <- function(hzthkArray, dimPermCounts) {
  stopifnot(all.equal(dim(hzthkArray), dimPermCounts))

  res <- apply(
    hzthkArray,
    MARGIN = which(names(dimPermCounts) != "vertical"),
    cumsum
  )

  # apply() loses the name of the "vertical" dimension
  tmp <- names(dim(res))
  idsvert <- which(!nzchar(tmp) & !tmp %in% names(dimPermCounts))
  names(dim(res))[[idsvert]] <- "vertical"

  if (!all(names(dim(res)) == names(dimPermCounts))) {
    # apply rearranges dimensions -> permutate to desired dimension order
    res <- aperm(res, perm = match(names(dim(res)), names(dimPermCounts)))
  }

  stopifnot(all.equal(dim(res), dimPermCounts))

  res
}


#--- * Functions to work with testRun outputs ------

colorTestReport <- function(x) {
  stopifnot(requireNamespace("cli"))

  # note: `fixed = TRUE` does not work
  gsub("\\<ok\\>", cli::col_green("ok"), x = x) |>
    gsub("\\<failed\\>", cli::col_red("failed"), x = _) |>
    gsub("\\<missing\\>", cli::col_yellow("missing"), x = _)
}


printColoredDF <- function(x, vars) {
  res <- apply(
    rbind(vars, x[, vars, drop = FALSE]),
    MARGIN = 2L,
    FUN = format,
    justify = "right"
  )

  for (kr in seq_len(nrow(res))) {
    cat(
      colorTestReport(paste(res[kr, ], collapse = " ")),
      fill = TRUE
    )
  }
}

#' Parse the command-line argument that selects test runs
#'
#' @param x A character string with comma-separated test run numbers,
#'   e.g., "1,2,51".
#' @param available Integer vector. Numbers of the existing test runs.
#'
#' @return Integer vector with the selected test runs;
#'   all `available` test runs if `x` is a negative number.
#' @noRd
parseTestRuns <- function(x, available) {
  ids <- suppressWarnings(
    as.integer(
      strsplit(x, split = ",", fixed = TRUE)[[1L]]
    )
  )

  if (length(ids) == 1L && isTRUE(ids < 0L)) {
    return(available)
  }

  if (length(ids) == 0L || !all(ids %in% available)) {
    stop(
      "Requested test runs ",
      shQuote(x),
      " are not a comma-separated list of existing test runs.",
      call. = FALSE
    )
  }

  ids
}


#' Limit the number of parallel jobs so that cores are not oversubscribed
#'
#' Each job runs SOILWAT2 with `nTasks` processes in mpi mode.
#'
#' @return Number of parallel jobs (integer).
#' @noRd
limitJobs <- function(jobs, swMode, nTasks = NULL, mpiExecutor = NULL) {
  if (jobs <= 1L || !identical(swMode, "mpi")) {
    return(jobs)
  }

  if (is.null(nTasks)) {
    message("Option '--jobs' requires '--ntasks' in mpi mode: use 1 job.")
    return(1L)
  }

  if (identical(mpiExecutor, "srun")) {
    message("Option '--jobs' is not implemented for 'srun': use 1 job.")
    return(1L)
  }

  maxJobs <- max(1L, parallel::detectCores() %/% nTasks, na.rm = TRUE)
  if (jobs > maxJobs) {
    message(
      "Reduce the number of jobs from ",
      jobs,
      " to ",
      maxJobs,
      " (",
      nTasks,
      " MPI tasks per job)."
    )
  }

  min(jobs, maxJobs)
}


#' Initialize the netCDF libraries of the R packages before forking
#'
#' The first use of `ncdf4` or `RNetCDF` within a forked process crashes on
#' macOS; it works if the parent process has opened a file before.
#'
#' @param fn File name of any netCDF.
#' @noRd
initializeNCLibraries <- function(fn) {
  ncdf4::nc_close(ncdf4::nc_open(fn))
  RNetCDF::close.nc(RNetCDF::open.nc(fn))
}


#' Call a function for `1, ..., n` in parallel and report results in order
#'
#' @param n Number of function calls.
#' @param fun A function with one argument (the number of the call).
#' @param jobs Number of calls that are executed at the same time,
#'   each by a forked process (if larger than 1).
#' @param onResult A function with two arguments (the number of the call and
#'   its result) that is called by the parent process in order of the numbers
#'   and as early as possible. The result is `NULL` if the forked process
#'   died.
#' @noRd
runJobs <- function(n, fun, jobs = 1L, onResult) {
  if (jobs <= 1L) {
    for (k in seq_len(n)) {
      onResult(k, fun(k))
    }
    return(invisible(NULL))
  }

  res <- vector(mode = "list", length = n)
  isDone <- logical(n)
  running <- list()
  kStart <- 1L # next call to start
  kReport <- 1L # next call to report

  while (kReport <= n) {
    while (length(running) < jobs && kStart <= n) {
      running[[as.character(kStart)]] <- parallel::mcparallel(
        fun(kStart),
        name = kStart
      )
      kStart <- kStart + 1L
    }

    # Returns NULL if no job finished within the timeout [seconds];
    # warns if a process died without returning a result
    finished <- suppressWarnings(
      parallel::mccollect(running, wait = FALSE, timeout = 1)
    )

    for (id in names(finished)) {
      k <- as.integer(id)
      res[k] <- finished[id]
      isDone[[k]] <- TRUE
      running[[id]] <- NULL
    }

    while (kReport <= n && isDone[[kReport]]) {
      onResult(kReport, res[[kReport]])
      res[kReport] <- list(NULL)
      kReport <- kReport + 1L
    }
  }

  invisible(NULL)
}


printReportRow <- function(x, colored = FALSE) {
  x <- do.call(sprintf, args = c(fmt = "%13s%12s%9s%27s%14s", as.list(x)))
  cat(msg = if (isTRUE(colored)) colorTestReport(x) else x, fill = TRUE)
}


findExampleSiteIndex <- function(id, domain) {
  which(domain == id, arr.ind = length(dim(domain)) == 2L)
}


#' Read values of a variable from a netCDF opened with `ncdf4`
#'
#' Equivalent to
#' `RNetCDF::var.get.nc(nc, var, collapse = FALSE, unpack = unpack)`
#' (unpacked values may differ by rounding): numeric values are of type double,
#' degenerate dimensions are kept, and values outside the valid range are `NA`.
#' The valid range is defined by attributes `valid_range`, `valid_min`, and
#' `valid_max`; if absent, then it ends before the fill value, i.e., before
#' `_FillValue` or the default fill value of the netCDF type (except bytes).
#'
#' @param nc An open netCDF (class `"ncdf4"`).
#' @param var Name of a variable (including coordinate variables) in `nc`.
#' @param unpack Logical. Apply attributes `scale_factor` and `add_offset`.
#' @noRd
getVarNC <- function(nc, var, unpack = TRUE) {
  x <- ncdf4::ncvar_get(
    nc,
    varid = var,
    collapse_degen = FALSE,
    raw_datavals = TRUE
  )
  if (is.character(x)) {
    return(x)
  }
  storage.mode(x) <- "double"

  getAtt <- function(att) {
    tmp <- ncdf4::ncatt_get(nc, varid = var, attname = att)
    if (isTRUE(tmp[["hasatt"]])) as.double(tmp[["value"]])
  }

  validRange <- getAtt("valid_range")
  validMin <- if (is.null(validRange)) getAtt("valid_min") else validRange[[1L]]
  validMax <- if (is.null(validRange)) getAtt("valid_max") else validRange[[2L]]

  if (is.null(validMin) && is.null(validMax)) {
    fill <- getAtt("_FillValue")

    if (is.null(fill) && var %in% names(nc[["var"]])) {
      fill <- switch(
        EXPR = nc[["var"]][[var]][["prec"]],
        double = ,
        float = 9.969209968386869e36, # NC_FILL_DOUBLE, NC_FILL_FLOAT
        int = -2147483647.0, # NC_FILL_INT
        short = -32767.0, # NC_FILL_SHORT
        `unsigned int` = 4294967295.0, # NC_FILL_UINT
        `unsigned short` = 65535.0, # NC_FILL_USHORT
        NULL
      )
    }

    # -2147483648 is `NA_integer_` in R, i.e., values are already NA
    if (isTRUE(is.finite(fill))) {
      x[if (fill > 0.0) x >= fill else x <= fill] <- NA
    }
  } else {
    x[x < max(validMin, -Inf) | x > min(validMax, Inf)] <- NA
  }

  if (isTRUE(unpack)) {
    scaleFactor <- getAtt("scale_factor")
    addOffset <- getAtt("add_offset")
    if (!is.null(scaleFactor)) {
      x <- x * scaleFactor
    }
    if (!is.null(addOffset)) {
      x <- x + addOffset
    }
  }

  x
}

#' Read all variables of a netCDF
#'
#' `RNetCDF::open.nc()` runs a garbage collection for each opened file which
#' dominates run time if many files are read; therefore, use `ncdf4` here.
#'
#' @param fn File name of a netCDF.
#' @param cache An environment or `NULL`. If an environment, then
#'   the content of `fn` is read from file only once and kept in `cache`.
#'
#' @return A list with elements
#'   * `vals`: named list with the (unpacked) values of each variable; equal to
#'     `RNetCDF::read.nc(nc, collapse = FALSE, unpack = TRUE)`
#'   * `varDims`: named list with the dimension names of each variable
#'     in order of the R array
#'   * `dimSizes`: named vector with the size of each dimension
#'   * `timeAtts`: named list with `units` and `calendar` of each
#'     coordinate variable
#'   * `globalAtts`: named list of the global attributes
readAllNC <- function(fn, cache = NULL) {
  stopifnot(requireNamespace("ncdf4"))

  if (!is.null(cache) && exists(fn, envir = cache, inherits = FALSE)) {
    return(get(fn, envir = cache, inherits = FALSE))
  }

  nc <- ncdf4::nc_open(fn)
  on.exit(ncdf4::nc_close(nc), add = TRUE)

  # `ncdf4` lists coordinate variables as dimensions;
  # combine them with the other variables in order of the file
  coords <- Filter(
    function(d) isTRUE(d[["dimvarid"]][["id"]] >= 0L),
    nc[["dim"]]
  )
  ids <- c(
    vapply(nc[["var"]], function(v) v[["id"]][["id"]], FUN.VALUE = NA_real_),
    vapply(coords, function(d) d[["dimvarid"]][["id"]], FUN.VALUE = NA_real_)
  )
  varDims <- c(
    lapply(
      nc[["var"]],
      function(v) {
        vapply(v[["dim"]], function(d) d[["name"]], FUN.VALUE = NA_character_)
      }
    ),
    lapply(coords, function(d) d[["name"]])
  )[order(ids)]

  vars <- names(varDims)

  res <- list(
    vals = lapply(
      stats::setNames(nm = vars),
      function(var) getVarNC(nc, var)
    ),
    varDims = varDims,
    dimSizes = vapply(
      nc[["dim"]],
      function(d) as.integer(d[["len"]]),
      FUN.VALUE = NA_integer_
    ),
    timeAtts = lapply(coords, function(d) d[c("units", "calendar")]),
    globalAtts = ncdf4::ncatt_get(nc, varid = 0L)
  )

  if (!is.null(cache)) {
    assign(fn, res, envir = cache)
  }

  res
}

#' Read a netCDF variable with its dimension names and units
#'
#' @param fn File name of a netCDF.
#' @param var Name of a variable in `fn`.
#'
#' @return A list with elements `x` (values as array; a 1-D variable is
#'   returned as 1-D array; packed values are not unpacked), `dims`
#'   (dimension names in order of the R array), and `units` (value of the units
#'   attribute, or "1" if absent).
readVarNC <- function(fn, var) {
  stopifnot(requireNamespace("ncdf4"))

  nc <- ncdf4::nc_open(fn)
  on.exit(ncdf4::nc_close(nc), add = TRUE)

  units <- ncdf4::ncatt_get(nc, varid = var, attname = "units")

  list(
    x = getVarNC(nc, var, unpack = FALSE),
    # Dimension names in order of the R array
    dims = if (var %in% names(nc[["var"]])) {
      vapply(
        nc[["var"]][[var]][["dim"]],
        function(d) d[["name"]],
        FUN.VALUE = NA_character_
      )
    } else {
      var # coordinate variable
    },
    units = if (isTRUE(units[["hasatt"]])) units[["value"]] else "1"
  )
}


readUnitsAttributeNC <- function(fname, var) {
  stopifnot(requireNamespace("RNetCDF"))

  nc <- RNetCDF::open.nc(fname)
  on.exit(RNetCDF::close.nc(nc), add = TRUE)

  RNetCDF::att.get.nc(nc, var, "units")
}


getGlobalAtt <- function(x, att) {
  tmp <- x[["globalAtts"]][[att]]
  if (is.null(tmp)) NA_character_ else tmp
}

#' Length of a week of a netCDF with weekly output
#'
#' Exampines the global attribute `"time_coverage_resolution"`
#' (ISO 8601 duration, e.g., "P7D") or time bounds.
#'
#' @param x Content of a netCDF, see [readAllNC()].
#' @param useTimeBounds A logical value. If the netCDF lacks the global
#' attribute `"time_coverage_resolution"`, then use the most common width
#' of the time bounds instead.
#'
#' @return Number of days per week (integer);
#' `NA` if the global attribute "frequency" is not "week" or
#' if the length of weeks cannot be determined.
getWeekLengthNC <- function(x, useTimeBounds = FALSE) {
  if (!identical(getGlobalAtt(x, "frequency"), "week")) {
    return(NA_integer_)
  }

  tcr <- getGlobalAtt(x, "time_coverage_resolution")

  if (!is.na(tcr)) {
    if (grepl("^P[0-9]+D$", tcr)) {
      as.integer(gsub("^P|D$", "", tcr))
    } else {
      NA_integer_
    }
  } else if (isTRUE(useTimeBounds)) {
    stopifnot(
      startsWith(x[["timeAtts"]][["time"]][["units"]], "days since")
    )
    tbnds <- matrix(x[["vals"]][["time_bnds"]], nrow = 2L)
    tmp <- table(round(tbnds[2L, ] - tbnds[1L, ])) |>
      sort(decreasing = TRUE)
    as.integer(names(tmp)[[1L]])
  } else {
    NA_integer_
  }
}


#' Convert calendar to spelling used by CFtime
cleanCalendar <- function(calendar) {
  calendar |>
    sub("allleap", "all_leap", x = _, fixed = TRUE) |>
    sub("365day", "365_day", x = _, fixed = TRUE) |>
    sub("366day", "366_day", x = _, fixed = TRUE)
}

#' Identify time step
#'
#' @param wkdays Number of days per week of SOILWAT2 output.
timeStep <- function(x, wkdays = 7L) {
  tmp <- diff(x) |>
    table() |>
    sort(decreasing = TRUE)
  tmp <- as.integer(names(tmp)[[1L]])

  if (tmp == 1L) {
    "day"
  } else if (tmp == wkdays) {
    "week"
  } else if (tmp %in% 28L:31L) {
    "month"
  } else if (tmp %in% 90L:92L) {
    "season"
  } else if (tmp %in% c(365L, 366L)) {
    "year"
  } else {
    stop("Time step not recognized.")
  }
}

#' Check time values
allEqualTimeValues <- function(
  timeValues,
  timeUnits,
  timeCalendar,
  timeBoundValues = NULL,
  startYear = NULL,
  endYear = NULL,
  simEndYear = NULL,
  earlyEndDate = NULL,
  trimOutputToSimulationTime = TRUE,
  wkdays = 7L
) {
  if (is.null(startYear) && is.null(endYear)) {
    return(TRUE)
  }

  timeCalendar <- cleanCalendar(timeCalendar)
  acceptableCalendars <- c("standard", "gregorian", "proleptic_gregorian")

  stopifnot(
    requireNamespace("RNetCDF"),
    timeCalendar %in% acceptableCalendars
  )

  # Determine time step
  ts <- timeStep(timeValues, wkdays = wkdays)

  # Calculate expectedTimeBounds for different time steps
  if (identical(ts, "week")) {
    # SOILWAT2 restarts the count of weeks for each year and
    # adds a partial week to complete the year
    # (unless a year is a multiple of wkdays, e.g., 365 days / 5 days)
    byWeek <- paste(wkdays, "days")
    years <- seq(startYear, min(endYear, earlyEndDate[["year"]]), by = 1L)
    expStartDates <- as.POSIXct(paste0(years, "-01-01"), tz = "UTC")
    expEndDates <- as.POSIXct(paste0(years, "-12-31"), tz = "UTC")

    if (!is.null(earlyEndDate) && isTRUE(endYear >= earlyEndDate[["year"]])) {
      n <- length(years)
      expEndDates[[n]] <- as.POSIXct(
        as.Date(paste(earlyEndDate, collapse = "-"), format = "%Y-%j"),
        tz = "UTC"
      )
    }

    expEndDates2 <- expEndDates + 86400L

    expectedTimeBounds <- list(
      lapply(
        seq_along(expStartDates),
        function(k) {
          seq(expStartDates[[k]], expEndDates[[k]], by = byWeek)
        }
      ) |>
        do.call(c, args = _),
      lapply(
        seq_along(expStartDates),
        function(k) {
          c(
            seq(expStartDates[[k]], expEndDates[[k]], by = byWeek)[-1L],
            expEndDates2[[k]]
          )
        }
      ) |>
        do.call(c, args = _)
    )

    # Remove a last partial week (unless end of year)
    netb <- length(expectedTimeBounds[[2L]])
    tmp <- as.POSIXlt(expectedTimeBounds[[2L]][[netb]])
    if (!(tmp$mon == 0L && tmp$mday == 1L)) {
      lastWidth <- diff(expectedTimeBounds[[2L]][c(netb - 1L, netb)])
      if (as.numeric(lastWidth, units = "days") < wkdays) {
        expectedTimeBounds[[2L]] <- expectedTimeBounds[[2L]][-netb]
      }
    }
  } else if (identical(ts, "season")) {
    # SOILWAT2 seasons are 1 = MAM, 2 = JJA, 3 = SON, 4 = DJF
    # DJF includes months from two calendar years

    # The first output is season 1 in year 1 (skipping Jan-Feb)
    expStartDate <- as.POSIXct(paste0(startYear, "-03-01"), tz = "UTC")

    expEndDate <- if (
      is.null(earlyEndDate) || isTRUE(endYear < earlyEndDate[["year"]])
    ) {
      if (
        isTRUE(trimOutputToSimulationTime) &&
          (is.null(simEndYear) || isTRUE(endYear >= simEndYear))
      ) {
        # The last output is season 3 in the last year (skipping Dec)
        as.POSIXct(paste0(endYear, "-11-30"), tz = "UTC")
      } else {
        # A season 4 that covers two output strides is included in the first
        # (including for nc output with untrimmed output stride)
        as.POSIXct(paste0(endYear + 1L, "-03-01"), tz = "UTC")
      }
    } else {
      # Early end date
      eed1 <- as.POSIXct(
        as.Date(paste(earlyEndDate, collapse = "-"), format = "%Y-%j"),
        tz = "UTC"
      )
      eed2 <- as.POSIXct(paste0(earlyEndDate[["year"]], "-11-30"), tz = "UTC")
      min(eed1, eed2)
    }

    expectedTimeBounds <- list(
      seq(expStartDate, expEndDate, by = "quarter"),
      seq(expStartDate, expEndDate + 86400L, by = "quarter")[-1L]
    )
  } else {
    # else: day, month, year
    expStartDate <- as.POSIXct(paste0(startYear, "-01-01"), tz = "UTC")

    expEndDate <- if (
      is.null(earlyEndDate) || isTRUE(endYear < earlyEndDate[["year"]])
    ) {
      as.POSIXct(paste0(endYear, "-12-31"), tz = "UTC")
    } else {
      as.POSIXct(
        as.Date(paste(earlyEndDate, collapse = "-"), format = "%Y-%j"),
        tz = "UTC"
      )
    }

    expectedTimeBounds <- list(
      seq(expStartDate, expEndDate, by = ts),
      seq(expStartDate, expEndDate + 86400L, by = ts)[-1L]
    )
  }

  # Dates to check
  neds <- seq_len(min(lengths(expectedTimeBounds)))
  expectedTimeBounds <- lapply(expectedTimeBounds, function(x) x[neds])

  expectedDates <- rowMeans(
    cbind(expectedTimeBounds[[1L]], expectedTimeBounds[[2L]])
  ) |>
    as.POSIXct(tz = "UTC", origin = "1970-01-01")

  timeDates <- RNetCDF::utcal.nc(
    value = timeValues,
    unitstring = timeUnits,
    type = "c"
  )

  # Compare dates
  resMsg <- all.equal(expectedDates, timeDates)

  if (!isTRUE(resMsg)) {
    resMsg <- paste("Time values:", toString(resMsg))
  }

  # Date bounds
  if (isTRUE(resMsg) && !is.null(timeBoundValues)) {
    # Date bounds to check
    timeBounds <- lapply(
      list(timeBoundValues[1L, ], timeBoundValues[2L, ]),
      function(x) {
        RNetCDF::utcal.nc(value = x, unitstring = timeUnits, type = "c")
      }
    )

    # Compare date bounds
    resMsg <- all.equal(expectedTimeBounds, timeBounds)

    if (!isTRUE(resMsg)) {
      resMsg <- paste("Time bounds:", toString(resMsg))
    }
  }

  resMsg
}

#' Convert dates to the format YYYY-dayOfYear
datesToYearDoy <- function(x) {
  yrs <- strsplit(as.character(x), split = "-", fixed = TRUE) |>
    vapply(function(x) as.integer(x[[1L]]), FUN.VALUE = NA_integer_)
  dpy <- lapply(table(yrs), function(n) seq_len(n)) |> unlist()
  paste(yrs, dpy, sep = "-")
}


#' Identify shared dates even if different units or calendars
#'
#' @param methodLeapDay Method for leap days.
#'   - `"CF"` treats calendars as is in regards to leap days (February 29)
#'   - `"SW"` represents how SOILWAT2 translates calendars used in inputs
#'       to the internally used standard calendar (also used for output),
#'       see details.
#'
#' @section Details:
#'  - `"noleap"` calendars: SOILWAT2 interprets inputs for days 60 and 365
#'    during a year that has a leap day in the standard calendar (e.g., 1980)
#'    as February 29 and December 30.
#'    The `"noleap"` calendar interprets them as February 28 and December 31.
#'  - `"all_leap"` calendars: SOILWAT2 ignores inputs for day 366 during years
#'    that have no leap day in the standard calendar (e.g., 1981).
sharedDates <- function(
  timeValues1,
  timeUnits1,
  calendar1,
  timeValues2,
  timeUnits2,
  calendar2,
  methodLeapDay = c("CF", "SW2")
) {
  methodLeapDay <- match.arg(methodLeapDay)

  if (requireNamespace("CFtime", quietly = TRUE)) {
    calendar1 <- cleanCalendar(calendar1)
    calendar2 <- cleanCalendar(calendar2)

    t1 <- CFtime::CFtime(
      definition = timeUnits1,
      calendar = calendar1,
      offsets = timeValues1
    ) |>
      CFtime::as_timestamp(format = "date")

    t2 <- CFtime::CFtime(
      definition = timeUnits2,
      calendar = calendar2,
      offsets = timeValues2
    ) |>
      CFtime::as_timestamp(format = "date")

    if (!identical(calendar1, calendar2) && identical(methodLeapDay, "SW2")) {
      # Convert dates to SOILWAT2 compatible YYYY-dayOfYear
      t1 <- datesToYearDoy(t1)
      t2 <- datesToYearDoy(t2)
    }
  } else {
    stopifnot(requireNamespace("RNetCDF"))

    acceptableCalendars <- c("standard", "gregorian", "proleptic_gregorian")

    if (!all(c(calendar1, calendar2) %in% acceptableCalendars)) {
      stop(
        "Install R package CFtime for ncTestRuns with non-standard calendars.",
        call. = FALSE
      )
    }

    t1 <- RNetCDF::utcal.nc(
      value = timeValues1,
      unitstring = timeUnits1,
      type = "c"
    ) |>
      as.Date() |>
      as.integer()

    t2 <- RNetCDF::utcal.nc(
      value = timeValues2,
      unitstring = timeUnits2,
      type = "c"
    ) |>
      as.Date() |>
      as.integer()
  }

  tShared <- intersect(t1, t2)

  list(
    sharedDates1 = which(t1 %in% tShared),
    sharedDates2 = which(t2 %in% tShared)
  )
}

#' Subset time temporally
temporalSubsetNC <- function(x, xTime, usedTimeSteps) {
  stopifnot(setequal(names(x), names(xTime)))

  res <- x

  msgFmt <-
    "Cannot have a total of %d dimension(s) while time is at position %d."

  for (kv in names(x)) {
    if (!is.null(xTime[[kv]]) && !is.null(xTime[[kv]][["nDim"]])) {
      nDims <- 1L + length(dim(x[[kv]]))

      if (isTRUE(xTime[[kv]][["idDim"]] == 1L)) {
        res[[kv]] <- switch(
          EXPR = nDims,
          x[[kv]][usedTimeSteps],
          x[[kv]][usedTimeSteps, drop = FALSE],
          x[[kv]][usedTimeSteps, , drop = FALSE],
          x[[kv]][usedTimeSteps, , , drop = FALSE],
          x[[kv]][usedTimeSteps, , , , drop = FALSE],
          x[[kv]][usedTimeSteps, , , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims - 1L, call. = FALSE)
        )
      } else if (isTRUE(xTime[[kv]][["idDim"]] == 2L)) {
        res[[kv]] <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 0L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 1L, xTime[[kv]][["idDim"]])),
          x[[kv]][, usedTimeSteps, drop = FALSE],
          x[[kv]][, usedTimeSteps, , drop = FALSE],
          x[[kv]][, usedTimeSteps, , , drop = FALSE],
          x[[kv]][, usedTimeSteps, , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims - 1L, call. = FALSE)
        )
      } else if (isTRUE(xTime[[kv]][["idDim"]] == 3L)) {
        res[[kv]] <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 0L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 1L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 2L, xTime[[kv]][["idDim"]])),
          x[[kv]][,, usedTimeSteps, drop = FALSE],
          x[[kv]][,, usedTimeSteps, , drop = FALSE],
          x[[kv]][,, usedTimeSteps, , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims - 1L, call. = FALSE)
        )
      } else if (isTRUE(xTime[[kv]][["idDim"]] == 4L)) {
        res[[kv]] <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 0L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 1L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 2L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 3L, xTime[[kv]][["idDim"]])),
          x[[kv]][,,, usedTimeSteps, drop = FALSE],
          x[[kv]][,,, usedTimeSteps, , drop = FALSE],
          x[[kv]][,,, usedTimeSteps, , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims - 1L, call. = FALSE)
        )
      } else if (isTRUE(xTime[[kv]][["idDim"]] == 5L)) {
        res[[kv]] <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 0L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 1L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 2L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 3L, xTime[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 4L, xTime[[kv]][["idDim"]])),
          x[[kv]][,,,, usedTimeSteps, drop = FALSE],
          x[[kv]][,,,, usedTimeSteps, , drop = FALSE],
          x[[kv]][,,,, usedTimeSteps, , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims - 1L, call. = FALSE)
        )
      } else {
        stop(
          "Position of time dimension at ",
          xTime[[kv]][["idDim"]],
          " is not implemented."
        )
      }
    }
  }

  res
}

#' Locate dimensions by their sizes
#'
#' Compares complete dimension sizes, e.g., a domain of 6 sites does not match
#' a time dimension of 806 time steps.
#'
#' @param dims Integer vector. Dimension sizes of a variable.
#' @param sizes Integer vector. Sizes of the consecutive dimensions to locate.
#' @param last Logical. If `TRUE`, then `sizes` must be the right-most
#'   dimensions.
#'
#' @return Position of the first of the located dimensions
#'   (of the first match); `NA` if not found.
locateDims <- function(dims, sizes, last = FALSE) {
  n <- length(dims)
  k <- length(sizes)

  if (k > n) {
    return(NA_integer_)
  }

  ids <- if (isTRUE(last)) n - k + 1L else seq_len(n - k + 1L)

  for (p in ids) {
    if (all(dims[p - 1L + seq_len(k)] == sizes)) {
      return(p)
    }
  }

  NA_integer_
}

#' Subset to example site and subset vertically
subsetNC <- function(
  x,
  ref,
  xdom,
  xid,
  limitVerticalToRef = FALSE,
  refVertical = NULL,
  xVertical = NULL
) {
  res <- x

  sizeDom <- dim(xdom)
  if (is.null(sizeDom)) {
    sizeDom <- length(xdom)
  }
  isGridded <- length(sizeDom) == 2L
  nDimDom <- length(sizeDom)

  stopifnot(length(xid) == nDimDom)

  if (missing(ref) || is.null(ref)) {
    dim_ref <- NULL
    dim_x <- lapply(x, dim)
    vars_toSubset <- names(dim_x)
  } else {
    ids <- intersect(names(x), names(ref))
    dim_ref <- lapply(ref[ids], dim)
    dim_x <- lapply(x[ids], dim)

    dim_diffs <- vector(length = length(dim_x))
    for (k in seq_along(dim_x)) {
      dim_diffs[[k]] <- !identical(dim_ref[[k]], dim_x[[k]])
    }

    vars_toSubset <- names(dim_x)[dim_diffs]
  }

  msgFmt <- paste(
    "Cannot have a total of %d dimension(s)",
    "while vertical is at position %d."
  )

  for (kv in vars_toSubset) {
    nDims <- length(dim_x[[kv]])
    xv <- x[[kv]]

    # Subset to comparable soil layers with reference
    if (
      isTRUE(limitVerticalToRef) &&
        !is.null(xVertical[[kv]]) &&
        !is.null(refVertical[[kv]]) &&
        !is.null(xVertical[[kv]][["nDim"]]) &&
        !is.null(refVertical[[kv]][["nDim"]]) &&
        xVertical[[kv]][["nDim"]] > refVertical[[kv]][["nDim"]]
    ) {
      usedVertical <- seq_len(refVertical[[kv]][["nDim"]])

      if (isTRUE(xVertical[[kv]][["idDim"]] == 1L)) {
        xv <- switch(
          EXPR = nDims,
          xv[usedVertical, drop = FALSE],
          xv[usedVertical, , drop = FALSE],
          xv[usedVertical, , , drop = FALSE],
          xv[usedVertical, , , , drop = FALSE],
          xv[usedVertical, , , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims, call. = FALSE)
        )
      } else if (isTRUE(xVertical[[kv]][["idDim"]] == 2L)) {
        xv <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 1L, xVertical[[kv]][["idDim"]])),
          xv[, usedVertical, drop = FALSE],
          xv[, usedVertical, , drop = FALSE],
          xv[, usedVertical, , , drop = FALSE],
          xv[, usedVertical, , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims, call. = FALSE)
        )
      } else if (isTRUE(xVertical[[kv]][["idDim"]] == 3L)) {
        xv <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 1L, xVertical[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 2L, xVertical[[kv]][["idDim"]])),
          xv[,, usedVertical, drop = FALSE],
          xv[,, usedVertical, , drop = FALSE],
          xv[,, usedVertical, , , drop = FALSE],
          xv[,, usedVertical, , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims, call. = FALSE)
        )
      } else if (isTRUE(xVertical[[kv]][["idDim"]] == 4L)) {
        xv <- switch(
          EXPR = nDims,
          stop(sprintf(msgFmt, 1L, xVertical[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 2L, xVertical[[kv]][["idDim"]])),
          stop(sprintf(msgFmt, 3L, xVertical[[kv]][["idDim"]])),
          xv[,,, usedVertical, drop = FALSE],
          xv[,,, usedVertical, , drop = FALSE],
          xv[,,, usedVertical, , , drop = FALSE],
          xv[,,, usedVertical, , , , drop = FALSE],
          stop("Not implemented for dimensions n = ", nDims, call. = FALSE)
        )
      } else {
        stop(
          "Position of vertical dimension at ",
          xVertical[[kv]][["idDim"]],
          " is not implemented."
        )
      }
    }

    # Identify which dimensions in output identify spatial domain
    id1 <- locateDims(dim_x[[kv]], sizes = sizeDom, last = TRUE)

    if (is.na(id1)) {
      # domain dimensions are not the right-most dimensions -> transpose
      id1 <- locateDims(dim_x[[kv]], sizes = sizeDom)
      stopifnot(!is.na(id1))
      idsDimDomain <- c(id1, if (isGridded) id1 + 1L)
      tmp <- seq_len(nDims)
      xv <- aperm(xv, perm = c(tmp[-idsDimDomain], idsDimDomain))
      dim_x[[kv]] <- dim(xv)
      id1 <- locateDims(dim_x[[kv]], sizes = sizeDom, last = TRUE)
    }

    idsDimDomain <- c(id1, if (isGridded) id1 + 1L)

    # Implemented only if domain dimensions are right-most dimensions
    stopifnot(idsDimDomain[[length(idsDimDomain)]] == nDims)

    tmp <- if (isGridded) {
      switch(
        EXPR = nDims,
        stop("Gridded output should not have one dimension."),
        xv[xid[[1L]], xid[[2L]]],
        xv[, xid[[1L]], xid[[2L]]],
        xv[,, xid[[1L]], xid[[2L]]],
        xv[,,, xid[[1L]], xid[[2L]]],
        xv[,,,, xid[[1L]], xid[[2L]]]
      )
    } else {
      switch(
        EXPR = nDims,
        xv[xid],
        xv[, xid],
        xv[,, xid],
        xv[,,, xid],
        xv[,,,, xid]
      )
    }

    res[[kv]] <- if (is.null(dim_ref[[kv]]) || !any(dim_ref[[kv]] == 1L)) {
      tmp
    } else {
      array(tmp, dim = dim_ref[[kv]]) # add drop degenerate dimension
    }
  }

  res
}

readValueAfterTag <- function(x, tag) {
  ln <- grep(paste0("^", tag), x, ignore.case = TRUE)

  if (!all(length(ln) == 1L, ln > 0L, ln <= length(x))) {
    str(ln)
    stop("Failed to locate tag ", shQuote(tag), call. = FALSE)
  }

  posComment <- regexpr("#", text = x[[ln]], fixed = TRUE)
  substr(
    x[[ln]],
    start = nchar(tag) + 1L,
    stop = if (posComment > 0L) posComment - 1L else nchar(x[[ln]])
  ) |>
    trimws()
}

getSitesFromTxt <- function(fn) {
  stopifnot(file.exists(fn))
  x <- readLines(fn)

  domainType <- readValueAfterTag(x, tag = "Domain") |>
    tolower()
  stopifnot(domainType %in% c("s", "xy"))

  if (identical(domainType, "s")) {
    readValueAfterTag(x, tag = "nDimS") |>
      as.integer()
  } else {
    nDimX <- readValueAfterTag(x, tag = "nDimX") |>
      as.integer()
    nDimY <- readValueAfterTag(x, tag = "nDimY") |>
      as.integer()
    nDimX * nDimY
  }
}

getSitesFromNC <- function(fn) {
  stopifnot(requireNamespace("RNetCDF"))

  nc <- RNetCDF::open.nc(fn)
  on.exit(RNetCDF::close.nc(nc), add = TRUE)
  # collapse = T: 1x1 -> 1
  x <- RNetCDF::read.nc(nc, collapse = FALSE, unpack = TRUE)

  isProjected <- "crs_projsc" %in% names(x)
  var_crs <- if (isProjected) "crs_projsc" else "crs_geogsc"
  crs <- RNetCDF::att.get.nc(nc, var_crs, attribute = "crs_wkt") |>
    sf::st_crs()

  isSites <- "site" %in% names(x)

  vars_xy <- if (isProjected) c("x", "y") else c("lon", "lat")
  xyvals <- x[vars_xy]

  xy <- if (isSites) {
    data.frame(xyvals)
  } else {
    ds <- lapply(xyvals, dim)
    if (length(ds[[1L]]) == 2L && isTRUE(all.equal(ds[[1L]], ds[[2L]]))) {
      lapply(xyvals, as.vector) |> data.frame()
    } else {
      expand.grid(xyvals)
    }
  }

  as.matrix(xy) |>
    sf::st_multipoint() |>
    sf::st_sfc(crs = crs) |>
    sf::st_cast(to = "POINT")
}


listInputWeather <- function(var, intsv, path) {
  ids <- which(intsv[["SW2 variable"]] == var)[[1L]]

  fname <- list.files(
    path = file.path(path, dirname(intsv[ids, "ncFileName"])),
    pattern = paste0(
      "\\<",
      strsplit(
        basename(intsv[ids, "ncFileName"]),
        split = "%",
        fixed = TRUE
      )[[1L]][[1L]]
    ),
    full.names = TRUE
  )

  lookup <- list.files(
    path = file.path(path, "Input_nc", "inWeather"),
    pattern = "index_weather.nc",
    full.names = TRUE
  )

  list(
    fname = if (length(fname) > 1L) fname[[1L]] else fname,
    var = intsv[ids, "ncVarName"],
    units = intsv[ids, "ncVarUnits"],
    ncTAxisName = intsv[ids, "ncTAxisName"],
    lookup = if (length(lookup) > 1L) lookup[[1L]] else lookup
  )
}

listOutputWeather <- function(var, varTag, path) {
  fname <- list.files(
    path = path,
    pattern = paste0("^", varTag, "_[[:print:]]+_day.nc$"),
    full.names = TRUE
  )

  res <- list(
    fname = if (length(fname) > 1L) fname[[1L]] else fname,
    var = var
  )

  c(
    res,
    list(
      units = if (length(fname) > 0L) {
        readUnitsAttributeNC(res[["fname"]], var)
      }
    )
  )
}


zeroOutNestedList <- function(x) {
  tmp <- unlist(as.relistable(x))
  tmp[] <- 0
  relist(tmp)
}

#' Position and size of a dimension of variables
#'
#' @param x Content of a netCDF, see [readAllNC()].
#' @noRd
getDimInfoNC <- function(x, vars, dimName) {
  res <- vector(mode = "list", length = length(vars))
  names(res) <- vars

  if (!dimName %in% names(x[["dimSizes"]])) {
    return(res)
  }

  for (k in seq_along(vars)) {
    idDim <- which(x[["varDims"]][[vars[[k]]]] == dimName)
    hasDim <- length(idDim) > 0L

    res[[k]] <- list(
      idDim = if (hasDim) idDim,
      nDim = if (hasDim) x[["dimSizes"]][[dimName]]
    )
  }

  res
}

#' Check that exactly the non-masked sites/grid cells were simulated
#'
#' A completed simulation has `progress_status` equal to one at every
#' non-masked site/grid cell and fill values elsewhere; independently of that,
#' output has values only at non-masked sites/grid cells.
#'
#' @param path Path to a completed testRun.
#' @return A message describing mismatches; an empty string if there are none.
#' @noRd
compareDomainMask <- function(path) {
  formatRuns <- function(x) toString(which(as.vector(x)))

  dom <- readVarNC(file.path(path, "Input_nc", "domain.nc"), "domain")
  isActive <- !is.na(dom[["x"]])

  resMsg <- NULL

  #--- Compare progress status against domain
  prog <- readVarNC(
    file.path(path, "Input_nc", "progress.nc"),
    "progress_status"
  )
  isDone <- !is.na(prog[["x"]]) & prog[["x"]] == 1L

  if (!identical(as.vector(isDone), as.vector(isActive))) {
    resMsg <- paste0(
      "Completed runs in progress_status (",
      formatRuns(isDone),
      ") differ from non-masked domain (",
      formatRuns(isActive),
      ")."
    )
  }

  #--- Compare output against domain
  fname_out <- list.files(
    file.path(path, "Output"),
    pattern = "^TEMP_.*[.]nc$",
    full.names = TRUE
  )

  if (length(fname_out) > 0L) {
    out <- readVarNC(fname_out[[1L]], "tasmax")
    ids <- match(dom[["dims"]], out[["dims"]])
    stopifnot(!anyNA(ids))
    hasOutput <- apply(!is.na(out[["x"]]), ids, any)

    if (!identical(as.vector(hasOutput), as.vector(isActive))) {
      resMsg <- c(
        resMsg,
        paste0(
          "Runs with values in ",
          basename(fname_out[[1L]]),
          " (",
          formatRuns(hasOutput),
          ") differ from non-masked domain (",
          formatRuns(isActive),
          ")."
        )
      )
    }
  } else {
    resMsg <- c(resMsg, "No TEMP output to compare against domain.")
  }

  paste(resMsg, collapse = " ")
}


#' Locate the output netCDFs that correspond to reference netCDFs
#'
#' Names of output netCDFs are `<outkey>_<startYear>-<endYear>_<period>.nc`
#' where the years are the start and end of an output stride.
#'
#' @param fnamesRef File names of reference netCDFs.
#' @param path Path to the output of a test run.
#' @param simEndYear End year of the test run: output is not expected for
#'   reference netCDFs that start later.
#' @param ignoreEndYear Logical. Ignore the end year of output strides to
#'   locate files. The last stride of a test run may end earlier than the one of
#'   the reference (if the simulation ends earlier) or later (if the output
#'   stride is not trimmed to the simulated time).
#'
#' @return A data.frame with the columns `ref` (expected elements of
#'   `fnamesRef`) and `out` (corresponding file name; `NA` if missing).
#' @noRd
locateOutputNCs <- function(
  fnamesRef,
  path,
  simEndYear,
  ignoreEndYear = FALSE
) {
  getStartYear <- function(x) {
    as.integer(sub("^.+_([0-9]{4})-(?:[0-9]{4}|Inf)_.+$", "\\1", basename(x)))
  }

  makeKey <- function(x) {
    x <- basename(x)
    if (isTRUE(ignoreEndYear)) {
      sub("(_[0-9]{4})-(?:[0-9]{4}|Inf)_", "\\1_", x)
    } else {
      x
    }
  }

  fnamesRef <- fnamesRef[getStartYear(fnamesRef) <= simEndYear]
  fnamesOut <- list.files(path = path, pattern = ".nc$", full.names = TRUE)

  data.frame(
    ref = fnamesRef,
    out = fnamesOut[match(makeKey(fnamesRef), makeKey(fnamesOut))],
    stringsAsFactors = FALSE
  )
}

#' Compare an output netCDF against the corresponding reference netCDF
#'
#' @param fnRef File name of the reference netCDF.
#' @param fn File name of the output netCDF, see [locateOutputNCs()].
#' @param cacheRef,cache Environments or `NULL`, see [readAllNC()].
#' @return A message describing differences; an empty string if there are none.
#' @noRd
compareNC <- function(
  fnRef,
  fn,
  vars_required,
  vars_other,
  checkMethod = c("values", "valuesFirst365", "structure"),
  idExampleSite = 1L,
  limitVerticalToRef = FALSE,
  simStartYear = NULL,
  simEndYear = NULL,
  earlyEndDate = NULL,
  trimOutputToSimulationTime = TRUE,
  wkdays = 7L,
  tolerance = sqrt(.Machine[["double.eps"]]),
  cacheRef = NULL,
  cache = NULL
) {
  checkMethod <- match.arg(checkMethod)

  resMsg <- NULL

  ncref <- readAllNC(fnRef, cache = cacheRef)
  xref <- ncref[["vals"]]

  nc2 <- readAllNC(fn, cache = cache)
  x2 <- nc2[["vals"]]
  x2TimeUnits <- nc2[["timeAtts"]][["time"]][["units"]]
  x2Calendar <- nc2[["timeAtts"]][["time"]][["calendar"]]

  vars_shared <- intersect(names(xref), names(x2))
  vars_test <- setdiff(vars_shared, vars_other)

  if (all(vars_required %in% vars_shared) && length(vars_test) > 0L) {
    # Check time values of current simulation
    tmp <- regmatches(
      x = basename(fn),
      m = regexec("[0-9]{4}-(?:[0-9]{4}|Inf)", basename(fn))
    )
    tmp <- strsplit(tmp[[1L]], split = "-", fixed = TRUE)[[1L]]
    yrs <- if (identical(tmp[[2L]], "Inf")) {
      c(as.integer(tmp[[1L]]), Inf)
    } else {
      as.integer(tmp)
    }

    # Check length of weeks: test output must agree with SOILWAT2 and
    # with reference output
    wk2 <- getWeekLengthNC(nc2, useTimeBounds = FALSE)
    wkRef <- getWeekLengthNC(ncref, useTimeBounds = TRUE)

    resMsg <- if (!is.na(wk2) || !is.na(wkRef)) {
      if (!isTRUE(wk2 == wkdays)) {
        paste0(
          "weeks of test output (time_coverage_resolution = ",
          if (is.na(wk2)) "missing" else paste0("P", wk2, "D"),
          ") differ from SOILWAT2 weeks of ",
          wkdays,
          " days"
        )
      } else if (!isTRUE(wkRef == wk2)) {
        paste0(
          "weeks of reference output (",
          if (is.na(wkRef)) "unknown length" else paste(wkRef, "days"),
          ") differ from weeks of test output (",
          wk2,
          " days)"
        )
      }
    }

    if (is.null(resMsg)) {
      resMsg <- allEqualTimeValues(
        timeValues = x2[["time"]],
        timeBoundValues = x2[["time_bnds"]],
        timeUnits = x2TimeUnits,
        timeCalendar = x2Calendar,
        startYear = max(simStartYear, yrs[[1L]]),
        # Files of fixed-length strides cover the entire stride if not trimmed
        endYear = if (
          isTRUE(trimOutputToSimulationTime) || !is.finite(yrs[[2L]])
        ) {
          min(simEndYear, yrs[[2L]])
        } else {
          yrs[[2L]]
        },
        simEndYear = simEndYear,
        earlyEndDate = earlyEndDate,
        trimOutputToSimulationTime = trimOutputToSimulationTime,
        wkdays = wkdays
      )
    }

    if (!isTRUE(resMsg)) {
      resMsg <- paste(
        shQuote(basename(fn)),
        "has unexpected time:",
        toString(resMsg)
      )
    } else {
      # Identify shared time and subset
      tmpTime <- sharedDates(
        timeValues1 = xref[["time"]],
        timeUnits1 = ncref[["timeAtts"]][["time"]][["units"]],
        calendar1 = ncref[["timeAtts"]][["time"]][["calendar"]],
        timeValues2 = x2[["time"]],
        timeUnits2 = x2TimeUnits,
        calendar2 = x2Calendar,
        methodLeapDay = "SW2"
      )

      if (identical(checkMethod, "valuesFirst365")) {
        ts <- timeStep(x2[["time"]], wkdays = wkdays)
        isStartYearLeap <- rSW2utils::isLeapYear(simStartYear)
        checkYear <- any(
          identical(ts, "year") && !isStartYearLeap,
          !identical(ts, "year")
        )
        if (identical(simStartYear, yrs[[1L]]) && checkYear) {
          tmpTime <- lapply(
            tmpTime,
            function(x) {
              switch(
                EXPR = ts,
                day = x[seq_len(365L)],
                week = x[seq_len(365L %/% wkdays)],
                month = x[seq_len(11L + if (isStartYearLeap) 0L else 1L)],
                year = x[if (isStartYearLeap) 0L else 1L]
              )
            }
          )
        } else {
          checkMethod <- "structure"
        }
      }

      # Subset to shared time
      targetVals <- temporalSubsetNC(
        x = xref[vars_test],
        xTime = getDimInfoNC(ncref, vars = vars_test, dimName = "time"),
        usedTimeSteps = tmpTime[["sharedDates1"]]
      )
      currentVals <- temporalSubsetNC(
        x = x2[vars_test],
        xTime = getDimInfoNC(nc2, vars = vars_test, dimName = "time"),
        usedTimeSteps = tmpTime[["sharedDates2"]]
      )

      # Subset current simulation to match space + vertical of target
      currentVals <- subsetNC(
        currentVals,
        ref = targetVals,
        xdom = x2[["domain"]],
        xid = findExampleSiteIndex(idExampleSite, x2[["domain"]]),
        limitVerticalToRef = limitVerticalToRef,
        refVertical = if (limitVerticalToRef) {
          getDimInfoNC(ncref, vars = vars_test, dimName = "vertical")
        },
        xVertical = if (limitVerticalToRef) {
          getDimInfoNC(nc2, vars = vars_test, dimName = "vertical")
        }
      )

      # Compare current with target
      msg <- if (grepl("values", checkMethod, fixed = TRUE)) {
        all.equal(
          target = targetVals,
          current = currentVals,
          tolerance = tolerance
        )
      } else {
        # Don't check values --> set all values to 0
        all.equal(
          target = zeroOutNestedList(targetVals),
          current = zeroOutNestedList(currentVals),
          tolerance = tolerance
        )
      }

      resMsg <- if (isTRUE(msg)) {
        ""
      } else {
        paste(
          shQuote(basename(fn)),
          "is not equal to reference:",
          toString(msg)
        )
      }
    }
  } else {
    resMsg <- paste(
      shQuote(basename(fn)),
      "has missing variable(s):",
      toString(setdiff(vars_required, vars_shared))
    )
  }

  resMsg
}


compareNCWeather <- function(
  input,
  output,
  idExampleSite,
  simStartDoy = 1L,
  tolerance = sqrt(.Machine[["double.eps"]])
) {
  stopifnot(requireNamespace("units"))

  resMsg <- NULL

  if (length(input[["fname"]]) == 0L) {
    resMsg <- "No input."
  } else if (length(output[["fname"]]) == 0L) {
    resMsg <- "No output."
  }

  if (isTRUE(nzchar(resMsg))) {
    return(resMsg)
  }

  ncin <- readAllNC(input[["fname"]])
  xin <- ncin[["vals"]]

  xlk <- if (
    length(input[["lookup"]]) == 1L && file.exists(input[["lookup"]])
  ) {
    readAllNC(input[["lookup"]])[["vals"]]
  }

  ncout <- readAllNC(output[["fname"]])
  xout <- ncout[["vals"]]

  if (isTRUE(!input[["var"]] %in% names(xin))) {
    resMsg <- paste(
      shQuote(basename(input[["fname"]])),
      "has missing variable:",
      input[["var"]]
    )
  } else if (isTRUE(!output[["var"]] %in% names(xout))) {
    resMsg <- paste(
      shQuote(basename(output[["fname"]])),
      "has missing variable:",
      output[["var"]]
    )
  } else {
    # identify input domain (remove time dimension)
    inDims <- dim(xin[[input[["var"]]]])
    idTimeDim <- which(inDims == length(xin[[input[["ncTAxisName"]]]]))
    xin[["dom"]] <- array(
      seq_len(prod(inDims[-idTimeDim])),
      dim = inDims[-idTimeDim]
    )

    wIndex <- if (is.null(xlk)) {
      # input domain is identical to output domain
      findExampleSiteIndex(idExampleSite, xin[["domain"]])
    } else {
      # use index lookup to identify example site in input domain
      tmp <- subsetNC(
        xlk[c("x_index", "y_index")],
        ref = NULL,
        xdom = xlk[["domain"]],
        xid = findExampleSiteIndex(idExampleSite, xlk[["domain"]])
      )
      if (length(dim(xlk[["domain"]])) %in% 1L:2L) {
        array(
          data = 1L + c(tmp[[1L]], tmp[[2L]]), # convert base0 to base1
          dim = c(1L, 2L),
          dimnames = list(NULL, c("row", "col"))
        )
      }
    }

    # Identify shared time and subset
    inTimeName <- if (is.null(input[["ncTAxisName"]])) {
      "time"
    } else {
      input[["ncTAxisName"]]
    }
    outTimeName <- if (is.null(output[["ncTAxisName"]])) {
      "time"
    } else {
      input[["ncTAxisName"]]
    }

    tmpTime <- sharedDates(
      timeValues1 = xin[[inTimeName]],
      timeUnits1 = ncin[["timeAtts"]][[inTimeName]][["units"]],
      calendar1 = ncin[["timeAtts"]][[inTimeName]][["calendar"]],
      timeValues2 = xout[[outTimeName]],
      timeUnits2 = ncout[["timeAtts"]][[outTimeName]][["units"]],
      calendar2 = ncout[["timeAtts"]][[outTimeName]][["calendar"]],
      methodLeapDay = "SW2"
    )

    # Subset to shared time
    targetVals <- temporalSubsetNC(
      x = xin[input[["var"]]],
      xTime = getDimInfoNC(ncin, vars = input[["var"]], dimName = inTimeName),
      usedTimeSteps = tmpTime[["sharedDates1"]]
    )
    currentVals <- temporalSubsetNC(
      x = xout[output[["var"]]],
      xTime = getDimInfoNC(
        ncout,
        vars = output[["var"]],
        dimName = outTimeName
      ),
      usedTimeSteps = tmpTime[["sharedDates2"]]
    )

    # Subset simulation to example site
    targetVals <- subsetNC(
      targetVals,
      ref = NULL,
      xdom = xin[["dom"]],
      xid = wIndex
    )[[input[["var"]]]]

    currentVals <- subsetNC(
      currentVals,
      ref = NULL,
      xdom = xout[["domain"]],
      xid = findExampleSiteIndex(idExampleSite, xout[["domain"]])
    )[[output[["var"]]]]

    # Convert units
    targetVals <- units::set_units(
      targetVals,
      value = input[["units"]],
      mode = "standard"
    ) |>
      units::set_units(value = output[["units"]], mode = "standard") |>
      units::drop_units()

    # Days with missing input: output is imputed, i.e., compare only days
    # with input values
    currentVals[is.na(targetVals)] <- NA

    # Output starts on StartDoy: days before StartDoy must lack output
    # (assumes that shared time starts on January 1 of the first year)
    if (simStartDoy > 1L) {
      targetVals <- as.vector(targetVals)
      currentVals <- as.vector(currentVals)
      targetVals[seq_len(simStartDoy - 1L)] <- NA
    }

    msg <- all.equal(
      target = targetVals,
      current = currentVals,
      tolerance = tolerance
    )

    if (isTRUE(msg)) {
      resMsg <- if (length(currentVals) >= 365L) {
        ""
      } else {
        paste(
          "Could not locate enough overlapping time to compare",
          "output",
          shQuote(output[["var"]]),
          "of",
          shQuote(basename(output[["fname"]])),
          "and",
          shQuote(input[["var"]]),
          "of",
          shQuote(basename(input[["fname"]]))
        )
      }
    } else {
      resMsg <- paste(
        "Output",
        shQuote(output[["var"]]),
        "of",
        shQuote(basename(output[["fname"]])),
        "is not equal to the input",
        shQuote(input[["var"]]),
        "of",
        shQuote(basename(input[["fname"]]))
      )
    }
  }

  resMsg
}

#' Check index lookup values independently of SOILWAT2
#'
#' For each input group that uses an index file created by SOILWAT2,
#' compute the expected input site or cell of every domain site or cell
#' from coordinates alone and compare it with the written index values.
#'
#' Expected matches:
#'   * site-based input: an input site with the same coordinates as the
#'     domain point (within `spatialTol`)
#'   * gridded input with 1-D coordinates: on each axis, the nearest cell
#'     center (ties accepted); the domain point must lie within the grid,
#'     i.e., within half a cell spacing of the nearest center (or within
#'     `spatialTol` for a 1x1 grid)
#'   * gridded input with 2-D coordinates: the nearest cell center
#'     (no check of the grid extent)
#'
#' @param path Path to a test run.
#' @param spatialTol Tolerance for matching coordinates, i.e., the value of
#'   `SpatialTolerance` in `Input/domain.in` of the test run.
#' @param geoVars Names of the geographic coordinate variables
#'   (longitude, latitude) in the domain file.
#' @param maxReport Maximal number of mismatches reported per input group.
#'
#' @return A character string: empty if all index values are as expected,
#'   otherwise a description of the mismatches.
checkIndexLookups <- function(
  path,
  spatialTol,
  geoVars = c("lon", "lat"),
  maxReport = 3L
) {
  #--- Helpers
  normLon <- function(x) ((x + 180) %% 360) - 180

  # Values of `v` for every element of the domain array (column-major)
  expandToDomain <- function(v, ddims, dsizes) {
    stopifnot(all(v[["dims"]] %in% ddims))
    idx <- as.matrix(expand.grid(lapply(dsizes, seq_len)))
    colnames(idx) <- ddims
    v[["x"]][idx[, v[["dims"]], drop = FALSE]]
  }

  fmt <- function(y, x) sprintf("(%.6g, %.6g)", y, x)

  #--- Inputs and domain
  tsv <- utils::read.delim(
    file.path(path, "Input_nc", "SW2_netCDF_input_variables.tsv"),
    check.names = FALSE
  )
  doNC <- as.character(tsv[["Do nc-input?"]]) == "1"

  stopifnot(is.numeric(spatialTol), length(spatialTol) == 1L, spatialTol >= 0)
  tiny <- max(spatialTol, 1e-9)

  idDom <- which(
    tsv[["SW2 input group"]] == "inDomain" & tsv[["SW2 variable"]] == "domain"
  )
  fnDom <- file.path(path, tsv[idDom, "ncFileName"])
  dom <- readVarNC(fnDom, tsv[idDom, "ncVarName"])
  ddims <- dom[["dims"]]
  dsizes <- dim(dom[["x"]])
  # Masked (inactive) sites or grid cells have no index values
  # (`_FillValue` of the domain variable is read as NA)
  activePoints <- which(!is.na(as.vector(dom[["x"]])))
  domXYNames <- c(tsv[idDom, "ncXAxisName"], tsv[idDom, "ncYAxisName"])

  resMsg <- NULL

  for (grp in setdiff(unique(tsv[["SW2 input group"]]), "inDomain")) {
    ids <- which(tsv[["SW2 input group"]] == grp & doNC)
    idIdx <- ids[tsv[ids, "SW2 variable"] == "indexSpatial"]
    if (length(idIdx) != 1L || length(ids) < 2L) {
      next
    }

    fnIdx <- file.path(path, tsv[idIdx, "ncFileName"])
    if (!file.exists(fnIdx)) {
      next
    }

    #--- Input file and its coordinates
    idIn <- setdiff(ids, idIdx)[[1L]]
    fnIn <- tsv[idIn, "ncFileName"]
    fnIn <- if (grepl("%", fnIn, fixed = TRUE)) {
      list.files(
        path = file.path(path, dirname(fnIn)),
        pattern = paste0(
          "^",
          strsplit(basename(fnIn), split = "%", fixed = TRUE)[[1L]][[1L]]
        ),
        full.names = TRUE
      )[[1L]]
    } else {
      file.path(path, fnIn)
    }

    isInSite <- identical(tsv[idIn, "ncDomainType"], "s")
    isInGeo <- identical(
      tsv[idIn, "ncCRSGridMappingName"],
      "latitude_longitude"
    )

    inX <- readVarNC(fnIn, tsv[idIn, "ncXAxisName"])
    inY <- readVarNC(fnIn, tsv[idIn, "ncYAxisName"])

    #--- Domain coordinates in the CRS (and units) of the input
    dvX <- readVarNC(fnDom, if (isInGeo) geoVars[[1L]] else domXYNames[[1L]])
    dvY <- readVarNC(fnDom, if (isInGeo) geoVars[[2L]] else domXYNames[[2L]])
    qx <- expandToDomain(dvX, ddims, dsizes)
    qy <- expandToDomain(dvY, ddims, dsizes)

    if (isInGeo) {
      qx <- normLon(qx)
      inX[["x"]][] <- normLon(inX[["x"]])
    } else {
      inX[["x"]][] <- convertUnits(
        as.vector(inX[["x"]]),
        inX[["units"]],
        dvX[["units"]]
      )
      inY[["x"]][] <- convertUnits(
        as.vector(inY[["x"]]),
        inY[["units"]],
        dvY[["units"]]
      )
    }

    # Signed difference in x (longitude wrapped for geographic inputs)
    dX <- function(a, b) if (isInGeo) normLon(a - b) else a - b

    #--- Compare written with expected index values
    bad <- NULL

    if (isInSite) {
      wS <- expandToDomain(
        readVarNC(fnIdx, "site_index"),
        ddims,
        dsizes
      )
      nIn <- length(inX[["x"]])

      for (i in activePoints) {
        isMatch <- abs(dX(inX[["x"]], qx[[i]])) <= tiny &
          abs(inY[["x"]] - qy[[i]]) <= tiny
        w <- wS[[i]]
        okW <- !is.na(w) && w >= 0 && w < nIn && isMatch[[w + 1L]]

        if (!okW) {
          bad <- c(
            bad,
            paste0(
              "simulation site/gridcell ",
              fmt(qy[[i]], qx[[i]]),
              " has site_index ",
              w,
              if (!is.na(w) && w >= 0 && w < nIn) {
                paste0(
                  " at ",
                  fmt(inY[["x"]][[w + 1L]], inX[["x"]][[w + 1L]])
                )
              },
              if (any(isMatch)) {
                paste0("; expected ", toString(which(isMatch) - 1L))
              } else {
                "; no input site matches (run should have failed)"
              }
            )
          )
        }
      }
    } else {
      wY <- expandToDomain(readVarNC(fnIdx, "y_index"), ddims, dsizes)
      wX <- expandToDomain(readVarNC(fnIdx, "x_index"), ddims, dsizes)

      if (length(inX[["dims"]]) == 1L) {
        #--- Gridded input with 1-D coordinates
        cy <- as.vector(inY[["x"]])
        cx <- as.vector(inX[["x"]])
        ny <- length(cy)
        nx <- length(cx)

        # Half cell spacing (1x1: spatialTol; one-row/column: other axis)
        hy <- if (ny > 1L) min(abs(diff(cy))) / 2 else NA_real_
        hx <- if (nx > 1L) min(abs(dX(cx[-1L], cx[-nx]))) / 2 else NA_real_
        if (is.na(hy) && is.na(hx)) {
          hy <- hx <- spatialTol
        } else if (is.na(hy)) {
          hy <- hx
        } else if (is.na(hx)) {
          hx <- hy
        }

        for (i in activePoints) {
          dy <- abs(cy - qy[[i]])
          dx <- abs(dX(cx, qx[[i]]))
          isInside <- min(dy) <= hy + tiny && min(dx) <= hx + tiny
          wy <- wY[[i]]
          wx <- wX[[i]]
          hasW <- !is.na(wy) &&
            !is.na(wx) &&
            wy >= 0 &&
            wy < ny &&
            wx >= 0 &&
            wx < nx
          okW <- isInside &&
            hasW &&
            dy[[wy + 1L]] <= min(dy) + tiny &&
            dx[[wx + 1L]] <= min(dx) + tiny

          if (!okW) {
            bad <- c(
              bad,
              paste0(
                "simulation site/gridcell ",
                fmt(qy[[i]], qx[[i]]),
                " has [y_index, x_index] [",
                wy,
                ", ",
                wx,
                "]",
                if (hasW) paste0(" at ", fmt(cy[[wy + 1L]], cx[[wx + 1L]])),
                if (isInside) {
                  paste0(
                    "; expected [",
                    toString(which(dy <= min(dy) + tiny) - 1L),
                    ", ",
                    toString(which(dx <= min(dx) + tiny) - 1L),
                    "]"
                  )
                } else {
                  "; point lies outside the input grid (run should have failed)"
                }
              )
            )
          }
        }
      } else {
        #--- Gridded input with 2-D coordinates: nearest cell center
        yDim <- tsv[idIn, "ncYDimName"]
        xDim <- tsv[idIn, "ncXDimName"]
        stopifnot(c(yDim, xDim) %in% inX[["dims"]])
        cy <- as.vector(inY[["x"]])
        cx <- as.vector(inX[["x"]])
        posInX <- as.matrix(expand.grid(lapply(dim(inX[["x"]]), seq_len)))
        colnames(posInX) <- inX[["dims"]]

        for (i in activePoints) {
          dxs <- dX(cx, qx[[i]]) * if (isInGeo) cos(qy[[i]] * pi / 180) else 1
          dist <- sqrt((cy - qy[[i]])^2 + dxs^2)
          wy <- wY[[i]]
          wx <- wX[[i]]
          k <- which(posInX[, yDim] == wy + 1L & posInX[, xDim] == wx + 1L)
          okW <- length(k) == 1L && dist[[k]] <= min(dist) + tiny

          if (!okW) {
            kb <- which(dist <= min(dist) + tiny)
            bad <- c(
              bad,
              paste0(
                "simulation site/gridcell ",
                fmt(qy[[i]], qx[[i]]),
                " has [y_index, x_index] [",
                wy,
                ", ",
                wx,
                "]",
                "; expected [",
                toString(posInX[kb, yDim] - 1L),
                ", ",
                toString(posInX[kb, xDim] - 1L),
                "]"
              )
            )
          }
        }
      }
    }

    if (length(bad) > 0L) {
      resMsg <- c(
        resMsg,
        paste0(
          basename(fnIdx),
          " (",
          grp,
          "): ",
          length(bad),
          " of ",
          length(qx),
          " simulation sites/gridcells with unexpected index: ",
          paste(utils::head(bad, maxReport), collapse = " | "),
          if (length(bad) > maxReport) " | ..."
        )
      )
    }
  }

  paste(resMsg, collapse = " ")
}


#' Check that two directories contain equal netCDFs
#'
#' @param cache1,cache2 Environments or `NULL`, see [readAllNC()].
#' @noRd
compareEqualityNCs <- function(
  dir1,
  dir2,
  tolerance = sqrt(.Machine[["double.eps"]]),
  cache1 = NULL,
  cache2 = NULL
) {
  tag1 <- shQuote(file.path(basename(dirname(dir1)), basename(dir1)))
  tag2 <- shQuote(file.path(basename(dirname(dir2)), basename(dir2)))

  fnames1 <- list.files(path = dir1, pattern = ".nc$")
  fnames2 <- list.files(path = dir2, pattern = ".nc$")

  resMsg <- list()
  im <- 0L

  testFileNames <- if (all(basename(fnames1) %in% basename(fnames2))) {
    basename(fnames1)
  } else {
    im <- im + 1L
    resMsg[[im]] <- paste(
      "Directories differ in files:",
      "\n *",
      tag1,
      "contains files that",
      tag2,
      "does not contain:",
      toString(setdiff(basename(fnames1), basename(fnames2))),
      "\n *",
      tag2,
      "contains files that",
      tag1,
      "does not contain:",
      toString(setdiff(basename(fnames2), basename(fnames1)))
    )
    intersect(basename(fnames1), basename(fnames2))
  }

  for (k in seq_along(testFileNames)) {
    tmp <- all.equal(
      readAllNC(file.path(dir1, testFileNames[[k]]), cache = cache1)[["vals"]],
      readAllNC(file.path(dir2, testFileNames[[k]]), cache = cache2)[["vals"]],
      tolerance = tolerance
    )
    if (!isTRUE(tmp)) {
      im <- im + 1L
      resMsg[[im]] <- paste(
        "File",
        shQuote(testFileNames[[k]]),
        "differs between",
        tag1,
        "and",
        tag2,
        ":",
        tmp
      )
    }
  }

  if (im == 0L) TRUE else resMsg
}

#------ . ------
