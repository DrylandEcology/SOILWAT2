#------------------------------------------------------------------------------#
# Execute and check a set of nc-based SOILWAT2 test runs
#
#   * Comprehensive set of spatial configurations of simulation domains and
#     input netCDFs (see tests/ncTestRuns/data-raw/metadata_testRuns.csv)
#   * (if available) Runs with daily inputs from external data sources
#     including Daymet, gridMET, and MACAv2METDATA
#   * One site/grid cell in the simulation domain is set up to correspond
#     to the reference run (which is equal to the "example" at tests/example);
#     the output of that site/grid cell is compared against the reference output
#
#   * This script will carry out the following checks
#     * Does simulation run succeed or fail as expected?
#     * Do the outputs for the site/grid cell that correspond to the
#       "reference" run match the values and/or structure of the outputs
#       of the "reference" run? If the test run differs in weather source
#       or weather calendar, then only structure but not values are compared.
#       Is any output file of the "reference" run missing?
#     * Do test runs with inputs of type NC_FLOAT produce the same output as
#       the same test run with inputs converted to NC_DOUBLE? (Their outputs
#       are compared against the "reference" for structure only, because
#       rounding to single precision can flip thresholds.)
#     * Do daily minimum and maximum air temperature and daily precipitation
#       amount match between inputs and outputs? Only the first 365 days of the
#       simulation runs are compared.
#
#
# Run this script as follows (command-line arguments are optional)
# ```
#   Rscript \
#       Rscript__ncTestRuns_02_checkTestRuns.R \
#       --path-to-ncTestRuns=<...> \
#       --path-to-sw2=<...> \
#       --swMode=<...> \
#       --ntasks=<...> \
#       --path-to-references=<...> \
#       --testRuns=<comma-separated numbers; -1 for all> \
#       --jobs=<number of test runs that are checked in parallel>
# ```
#------------------------------------------------------------------------------#

#------ . ------
#------ Settings ------

treatWarningsAsErrors <- FALSE
reportWarnings <- TRUE
comparableInputCalendars <- c(NA, "standard", "allleap")


#------ Requirements ------
stopifnot(
  requireNamespace("RNetCDF", quietly = TRUE),
  requireNamespace("ncdf4", quietly = TRUE),
  requireNamespace("CFtime", quietly = TRUE),
  requireNamespace("sf", quietly = TRUE),
  requireNamespace("units", quietly = TRUE)
)


#------ . ------
#------ Grab command line arguments (if any)
args <- commandArgs(trailingOnly = TRUE)

ids <- grepl("--testRuns", args, fixed = TRUE)
reqTestRuns <- if (any(ids)) {
  sub("--testRuns", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws()
} else {
  "-1"
}

ids <- grepl("--jobs", args, fixed = TRUE)
nJobs <- if (any(ids)) {
  sub("--jobs", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws() |>
    as.integer()
} else {
  1L
}

stopifnot(length(nJobs) == 1L, is.finite(nJobs), nJobs >= 1L)

ids <- grepl("--swMode", args, fixed = TRUE)
swMode <- if (any(ids)) {
  sub("--swMode", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws() |>
    tolower()
} else {
  "nc"
}

stopifnot(swMode %in% c("nc", "mpi"))

ids <- grepl("--ntasks", args, fixed = TRUE)
nTasks <- if (any(ids)) {
  tmp <- sub("--ntasks", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws()
  # An empty value (option not set) means "unspecified"
  if (nzchar(tmp)) as.integer(tmp)
}


#------ Paths (possibly as command-line arguments) ------
ids <- grepl("--path-to-ncTestRuns", args, fixed = TRUE)
dir_prj <- if (any(ids)) {
  sub("--path-to-ncTestRuns", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws()
} else {
  ".."
}

ids <- grepl("--path-to-sw2", args, fixed = TRUE)
fname_sw2 <- if (any(ids)) {
  sub("--path-to-sw2", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws()
} else {
  file.path(dir_prj, "..", "..", "bin", "SOILWAT2")
}

stopifnot(file.exists(fname_sw2))

ids <- grepl("--path-to-references", args, fixed = TRUE)
path_refFolder <- if (any(ids)) {
  sub("--path-to-references", "", args[ids], fixed = TRUE) |>
    sub("=", "", x = _, fixed = TRUE) |>
    trimws()
} else {
  file.path("tests", "ncTestRuns", "results", "referenceRuns")
}


dir_dataraw <- file.path(dir_prj, "data-raw")
stopifnot(dir.exists(dir_dataraw))

dir_R <- file.path(dir_prj, "R")
stopifnot(dir.exists(dir_R))

dir_results <- file.path(dir_prj, "results")
stopifnot(dir.exists(dir_results))

dir_testRunsTemplates <- file.path(dir_results, "testRunsTemplates")
stopifnot(dir.exists(dir_testRunsTemplates))

dir_testRuns <- file.path(dir_results, "testRuns")
dir.create(dir_testRuns, recursive = TRUE, showWarnings = FALSE)


#------ . ------
#------ Load functions ------
copyDir <- NULL
runSW2 <- NULL
detectMPIExecutor <- NULL
getSitesFromTxt <- NULL
getSitesFromNC <- NULL
locateExampleSite <- NULL
valueEarlyEndDate <- NULL
appendToMessage <- NULL
compareEqualityNCs <- NULL
convertFloatInputsToDouble <- NULL
compareDomainMask <- NULL
checkIndexLookups <- NULL
readValueAfterTag <- NULL
compareNC <- NULL
compareNCWeather <- NULL
listInputWeather <- NULL
listOutputWeather <- NULL
printReportRow <- NULL
getSW2WeekLength <- NULL
parseTestRuns <- NULL
limitJobs <- NULL
initializeNCLibraries <- NULL
runJobs <- NULL
readAllNC <- NULL
locateOutputNCs <- NULL

res <- lapply(
  list.files(path = dir_R, pattern = ".R$", full.names = TRUE),
  source
)

mpiExecutor <- if (identical(swMode, "mpi")) detectMPIExecutor()

nJobs <- limitJobs(
  nJobs,
  swMode = swMode,
  nTasks = nTasks,
  mpiExecutor = mpiExecutor
)

if (nJobs > 1L && identical(swMode, "mpi")) {
  # By default, each call to Open MPI's `mpirun` binds its processes to the same
  # first cores (v4: OMPI_*, v5: PRTE_*)
  Sys.setenv(
    OMPI_MCA_hwloc_base_binding_policy = "none",
    PRTE_MCA_hwloc_default_binding_policy = "none"
  )
}


#------ . ------
#------ Length of output week of SOILWAT2 ------
# The example inputs of the weather generator ("mkv_covar.in") provide
# 7-day weeks; SOILWAT2 compiled with other week lengths fails to read them
wkdays <- getSW2WeekLength(fname_sw2)
expectWGenFailure <- wkdays != 7L


#------ . ------
#------ Load data ------

#--- * Specifications of test runs ------
listTestRuns <- utils::read.csv(
  file = file.path(dir_dataraw, "metadata_testRuns.csv")
)

listTestRuns <- listTestRuns[order(listTestRuns[["testrun"]]), , drop = FALSE]

#--- * Test runs for full equality to their reference ------
# Single-site run whose tag corresponds to the name of its reference,
# e.g., "dom-s-1-geog_in-s-geog-1" to "referenceRuns/example" and
# "dom-s-1-geog_in-s-geog-1-wGen" to "referenceRuns/example-wGen"
tagFullEqualityRun <- function(reference) {
  sub("^example", "dom-s-1-geog_in-s-geog-1", reference)
}

# Each reference requires exactly one such test run that is expected to
# succeed (checked across all test runs, i.e., before subsetting)
for (ref in unique(listTestRuns[["reference"]])) {
  ids <- which(
    listTestRuns[["tag"]] == tagFullEqualityRun(ref) &
      listTestRuns[["reference"]] == ref
  )

  if (
    length(ids) != 1L ||
      !identical(tolower(listTestRuns[ids, "expectation"]), "success")
  ) {
    stop(
      "Reference '", ref, "' requires exactly one test run ",
      "with tag '", tagFullEqualityRun(ref), "' that is expected to succeed ",
      "(found ", length(ids), ") for the full-equality check.",
      call. = FALSE
    )
  }
}

ids <- which(
  listTestRuns[["testrun"]] %in%
    parseTestRuns(reqTestRuns, available = listTestRuns[["testrun"]])
)
listTestRuns <- listTestRuns[ids, , drop = FALSE]

testRunTags <- paste0(
  "testRun-",
  formatC(listTestRuns[["testrun"]], width = 2L, flag = 0L),
  "__",
  listTestRuns[["tag"]]
)

testRunsTemplates <- list.dirs(
  path = dir_testRunsTemplates,
  full.names = TRUE,
  recursive = FALSE
)


vars_required <- c("lat", "lon", "domain", "time", "time_bnds")
vars_other <- c(
  vars_required,
  "x",
  "y",
  "site",
  "crs_geogsc",
  "crs_projsc",
  "lat_bnds",
  "lon_bnds",
  "vertical",
  "vertical_bnds",
  "pfts",
  "time_bnds"
)

#--- List of excluded warning
fep <- file.path(dir_dataraw, "logfileExclusionPatterns.txt")
listExclusionPatterns <- if (file.exists(fep)) {
  readLines(fep)
}


#--- * Specifications of reference runs ------
refRuns <- unique(listTestRuns[["reference"]])

tmp <- file.path(dir_prj, "..", "..", path_refFolder)

hasRefRuns <- list.dirs(tmp, full.names = FALSE, recursive = FALSE)
stopifnot(refRuns %in% hasRefRuns)

dir_refOutput <- stats::setNames(file.path(tmp, refRuns, "Output"), refRuns)

fnames_ref <- lapply(
  dir_refOutput,
  list.files,
  pattern = ".nc$",
  full.names = TRUE
)
# Reference output is missing if all selected test runs use the weather
# generator and are expected to fail (see above)
allWGen <- all(listTestRuns[["inWeather"]] %in% c("wGen", "wGenNC"))
stopifnot(any(lengths(fnames_ref) > 0L) || (expectWGenFailure && allWGen))


#------ . ------
#------ Prepare test outcome report ------
resTestRuns <- data.frame(
  TestName = testRunTags,
  TestNameShort = vapply(
    strsplit(testRunTags, split = "__", fixed = TRUE),
    function(x) x[[1L]],
    FUN.VALUE = NA_character_
  ),
  Expectation = NA,
  CheckRun = "not run",
  MessageRun = "",
  CompToRef = "missing",
  CompToWeather = "missing",
  stringsAsFactors = FALSE
)

rownames(resTestRuns) <- NULL

nTestRuns <- nrow(resTestRuns)

hasCCLI <- isTRUE(requireNamespace("cli", quietly = TRUE))

vars_report <- c(
  "TestNameShort",
  "Expectation",
  "CheckRun",
  "CompToRef",
  "CompToWeather"
)
stopifnot(vars_report %in% colnames(resTestRuns))

cat(
  "\nExecute and check",
  nTestRuns,
  "ncTestRuns with SOILWAT2 weeks of",
  wkdays,
  "days",
  if (nJobs > 1L) paste0("(", nJobs, " parallel jobs)"),
  "...",
  fill = TRUE
)
msg <- "\nSummary of test outcomes:"
cat(if (hasCCLI) cli::style_bold(msg) else msg, fill = TRUE)
printReportRow(vars_report, colored = hasCCLI)


#------ . ------
#------ Execute nc-testRuns ------

# Content of reference netCDFs is read only once
cacheRef <- new.env(parent = emptyenv())

#' Execute and check one testRun
#'
#' @param k0 Row of `listTestRuns` and of `resTestRuns`.
#' @return The completed row `k0` of `resTestRuns`.
checkTestRun <- function(k0) {
  kt <- which(testRunTags[[k0]] == basename(testRunsTemplates))
  if (length(kt) != 1L) {
    return(resTestRuns[k0, , drop = FALSE])
  }

  resTestRuns[k0, "Expectation"] <- tolower(listTestRuns[k0, "expectation"])

  # Weather generator fails if weeks are not 7 days long (see above)
  expectWGenError <- expectWGenFailure &&
    listTestRuns[k0, "inWeather"] %in% c("wGen", "wGenNC")

  if (expectWGenError) {
    resTestRuns[k0, "Expectation"] <- "error"
  }

  expectFailure <- identical(resTestRuns[k0, "Expectation"], "error")

  #--- * Create testRun from template ------
  dir_testRun <- file.path(dir_testRuns, testRunTags[[k0]])

  unlink(dir_testRun, recursive = TRUE)

  stopifnot(
    copyDir(
      from = testRunsTemplates[[kt]],
      to = dir_testRun
    )
  )

  # Learn about simulation domain
  nDomain <- file.path(dir_testRun, "Input", "domain.in") |>
    getSitesFromTxt()

  spatialTol <- file.path(dir_testRun, "Input", "domain.in") |>
    readLines() |>
    readValueAfterTag(tag = "SpatialTolerance") |>
    as.numeric()

  #--- * Execute testRun ------
  hasFloatInputs <- identical(
    tolower(listTestRuns[k0, "inputVarType"]),
    "float"
  )

  runTestRun <- function(path) {
    runSW2(
      sw2 = fname_sw2,
      path_inputs = path,
      mode = swMode,
      # don't use more processes than sites in the simulation domain
      nTasks = min(nDomain, nTasks),
      mpiExecutor = mpiExecutor,
      stopRestart = identical(listTestRuns[k0, "StopRestart"], "yes"),
      # Stop after "restartAfterDays" (see "metadata_testRuns.csv") so that
      # the first day after the restart ends one or more time periods:
      #   * 1642 days: 1984-06-30 (doy 182) ends a heptad week and a month
      #   * 1795 days: 1984-11-30 (doy 335) ends a pentad week, a month,
      #     and a season
      #   * 1826 days: 1984-12-31 (doy 366) ends a year (and thus a week)
      #     and a month
      # or continues partial time periods:
      #   * 45 days: 1980-02-15 (doy 46) continues a week, a month, and
      #     the incomplete first DJF season (which is not output)
      stopRestartAfterDays = listTestRuns[k0, "restartAfterDays"],
      stopExtend = if (!identical(listTestRuns[k0, "StopExtend"], "no")) {
        listTestRuns[k0, "StopExtend"]
      }
    )
  }

  res <- runTestRun(dir_testRun)

  hasSW2Error <- !is.null(res[["msg"]])

  #--- * Check output ------
  dir_testRunOutput <- file.path(dir_testRun, "Output")

  fname_logfiles <- list.files(
    path = file.path(dir_testRun, "logs"),
    pattern = "logfile.log",
    full.names = TRUE
  )
  has_logfile <- length(fname_logfiles) > 0L

  logfile <- if (has_logfile) {
    lapply(fname_logfiles, readLines) |>
      do.call(c, args = _)
  }

  if (length(listExclusionPatterns) > 0L) {
    idsRemove <- lapply(listExclusionPatterns, grep, x = logfile) |>
      unlist() |>
      unique()
    if (length(idsRemove) > 0L) {
      logfile <- logfile[-idsRemove]
    }
  }

  resTestRuns[k0, "MessageRun"] <- appendToMessage(
    hasMsg = res[["msg"]],
    newMsg = paste(logfile, collapse = " ")
  )

  if (expectFailure) {
    #--- ..** Expected error ------
    # Expect: logfile with error message
    # (that contains a specific text for some test runs)
    expectedText <- if (expectWGenError) {
      # weather generator inputs
      "mkv_covar.in"
    } else if (identical(listTestRuns[k0, "StopExtend"], "raiseEndTrimmed")) {
      # output files are too short for the raised simulation end date
      "does not match expected size of dimension 'time'"
    } else if (identical(listTestRuns[k0, "StopExtend"], "raiseEndRenamed")) {
      # names of output files differ for the raised simulation end date
      "output of a previous run is expected in a missing file"
    } else {
      "ERROR:"
    }

    hasExpectedError <- any(
      grepl("ERROR:", x = logfile, fixed = TRUE) &
        grepl(expectedText, x = logfile, fixed = TRUE)
    )

    if (has_logfile && hasExpectedError) {
      resTestRuns[k0, "CheckRun"] <- "ok"
    } else {
      resTestRuns[k0, "CheckRun"] <- "failed"
      resTestRuns[k0, "MessageRun"] <- appendToMessage(
        hasMsg = res[["msg"]],
        newMsg = "Failed to produce expected error."
      )
    }

    resTestRuns[k0, "CompToRef"] <- "skipped"
    resTestRuns[k0, "CompToWeather"] <- "skipped"
  } else {
    #--- ..** Expected success ------
    res <- if (treatWarningsAsErrors) {
      # Expect: no logfile or logfile without any message
      is.null(logfile) || length(logfile) == 0L
    } else {
      # Expect: no logfile or logfile without error message
      !any(grepl("ERROR:", x = logfile, fixed = TRUE))
    }

    fnames_output <- list.files(path = dir_testRunOutput, pattern = ".nc$")

    if (isTRUE(res) && !hasSW2Error) {
      if (length(fnames_output) > 0L) {
        resTestRuns[k0, "CheckRun"] <- "ok"
      } else {
        resTestRuns[k0, "MessageRun"] <- appendToMessage(
          hasMsg = resTestRuns[k0, "MessageRun"],
          newMsg = "No output."
        )
        resTestRuns[k0, "CheckRun"] <- "failed"
      }
    } else {
      resTestRuns[k0, "CheckRun"] <- "failed"
    }

    #--- ....*** Check index lookup netCDFs ------
    ilnc <- list.files(
      file.path(dir_testRun, "Input_nc"),
      pattern = "index_[[:print:]]+.nc$",
      recursive = TRUE
    )

    if (
      !identical(length(ilnc) > 0L, listTestRuns[k0, "expectIndexLookup"] > 0L)
    ) {
      resTestRuns[k0, "CheckRun"] <- "failed"
      resTestRuns[k0, "MessageRun"] <- appendToMessage(
        hasMsg = resTestRuns[k0, "MessageRun"],
        newMsg = paste0(
          "Expected ",
          if (listTestRuns[k0, "expectIndexLookup"] == 0L) "no ",
          "index lookup netCDFs but found n = ",
          length(ilnc),
          "."
        )
      )
    }

    #--- ....*** Check index lookup values ------
    # Compare index lookup against values computed independently
    if (identical(resTestRuns[k0, "CheckRun"], "ok") && length(ilnc) > 0L) {
      msg <- try(
        checkIndexLookups(dir_testRun, spatialTol = spatialTol),
        silent = TRUE
      )

      if (inherits(msg, "try-error") || nzchar(msg)) {
        resTestRuns[k0, "CheckRun"] <- "failed"
        resTestRuns[k0, "MessageRun"] <- appendToMessage(
          hasMsg = resTestRuns[k0, "MessageRun"],
          newMsg = paste("Index lookup check:", as.character(msg))
        )
      }
    }

    #--- ....*** Check that domain is applied to correct runs ------
    if (identical(resTestRuns[k0, "CheckRun"], "ok")) {
      msg <- compareDomainMask(dir_testRun)

      if (nzchar(msg)) {
        resTestRuns[k0, "CheckRun"] <- "failed"
        resTestRuns[k0, "MessageRun"] <- appendToMessage(
          hasMsg = resTestRuns[k0, "MessageRun"],
          newMsg = msg
        )
      }
    }

    #--- Comparison of values at the reference/example site ------
    if (identical(resTestRuns[k0, "CheckRun"], "ok")) {
      # Tolerance of value comparisons (mean relative difference)
      #   * Default: square root of the machine epsilon of double precision
      #     (as default of `all.equal()`); this includes testRuns with inputs
      #     of type NC_FLOAT because their values are compared against the
      #     same testRun with inputs converted to NC_DOUBLE (see below)
      #   * Packed output: square root of the machine epsilon of single
      #     precision (FLT_EPSILON = 2^-23), i.e., about 3.5e-4;
      #     this is about ten times the largest expected packing error
      #     (16-bit packed tasmax: half a packing step of 4.6e-4 C relative
      #     to mean absolute tasmax of about 13 C, i.e., about 3.5e-5)
      testTolerance <- if (
        identical(tolower(listTestRuns[k0, "packOutput"]), "yes")
      ) {
        sqrt(2.0^-23.0)
      } else {
        sqrt(.Machine[["double.eps"]])
      }

      refName <- listTestRuns[k0, "reference"]

      #--- Identify simulation run corresponding to example site
      idSimExampleSite <-
        file.path(dir_testRunOutput, fnames_output[[1L]]) |>
        getSitesFromNC() |>
        locateExampleSite()

      stopifnot(length(idSimExampleSite) == 1L)

      #--- ....*** Comparisons to reference simulation output ------
      # This section checks values only for the example site
      usedFnamesRef <- fnames_ref[[refName]]

      if (length(usedFnamesRef) > 0L) {
        ok <- TRUE
        outkeysWithMsg <- NULL

        checkMethod <- if (
          listTestRuns[k0, "inWeather"] %in%
            c("sw2", "wGen", "wGenNC", "txt")
        ) {
          if (
            isTRUE(
              listTestRuns[k0, "calendarWeather"] %in% comparableInputCalendars
            )
          ) {
            "values" # compare all values
          } else {
            "valuesFirst365" # compare values of the first year (minus leap day)
          }
        } else {
          "structure" # compare structure of data but not values
        }

        if (hasFloatInputs) {
          # Rounding inputs to single precision can flip a threshold
          # (e.g., rain vs. snow) and propagate to large differences:
          # compare structure against the reference and values against the
          # same testRun with inputs converted to NC_DOUBLE (see below)
          checkMethod <- "structure"
        }

        # Select runs for equality to references
        # (see `tagFullEqualityRun()`; independent of test run number)
        doFullEquality <- identical(
          listTestRuns[k0, "tag"],
          tagFullEqualityRun(refName)
        )

        # Content of output netCDFs is reused if compared more than once
        cacheOut <- if (doFullEquality || hasFloatInputs) {
          new.env(parent = emptyenv())
        }

        #--- ....**** Check for missing output files ------
        # End years of output strides may differ from the reference if
        # simulations end in another year (references end in 2010) or if output
        # strides are not trimmed (runs with time extension)
        listOutput <- locateOutputNCs(
          fnamesRef = usedFnamesRef,
          path = dir_testRunOutput,
          simEndYear = listTestRuns[k0, "simEndYear"],
          ignoreEndYear = listTestRuns[k0, "simEndYear"] != 2010L ||
            !identical(listTestRuns[k0, "StopExtend"], "no")
        )

        isMissing <- is.na(listOutput[["out"]])

        if (any(isMissing)) {
          ok <- FALSE
          resTestRuns[k0, "MessageRun"] <- appendToMessage(
            hasMsg = resTestRuns[k0, "MessageRun"],
            newMsg = paste0(
              "Missing output files (n = ",
              sum(isMissing),
              "), e.g., for reference ",
              toString(
                shQuote(
                  utils::head(basename(listOutput[isMissing, "ref"]), 3L)
                )
              ),
              "."
            )
          )
          listOutput <- listOutput[!isMissing, , drop = FALSE]
        }

        #--- ....**** Compare example simulation subset to reference ------
        endEarly <- identical(listTestRuns[k0, "endEarly"], "yes") ||
          identical(listTestRuns[k0, "endEarlyWithLimitedForcing"], "yes")

        for (kr in seq_len(nrow(listOutput))) {
          msg <- try(
            compareNC(
              fnRef = listOutput[kr, "ref"],
              fn = listOutput[kr, "out"],
              vars_required = vars_required,
              vars_other = vars_other,
              idExampleSite = idSimExampleSite,
              checkMethod = checkMethod,
              limitVerticalToRef = !identical(
                listTestRuns[k0, "inputSoilProfile"],
                "standard"
              ),
              simStartYear = listTestRuns[k0, "simStartYear"],
              simEndYear = listTestRuns[k0, "simEndYear"],
              earlyEndDate = if (endEarly) {
                valueEarlyEndDate()
              },
              trimOutputToSimulationTime = identical(
                listTestRuns[k0, "StopExtend"],
                "no"
              ),
              wkdays = wkdays,
              tolerance = testTolerance,
              cacheRef = cacheRef,
              cache = cacheOut
            ),
            silent = TRUE
          )

          thisok <- !inherits(msg, "try-error") && !nzchar(msg)
          ok <- ok && thisok

          if (!thisok && nzchar(msg)) {
            tmp <- strsplit(
              basename(listOutput[kr, "ref"]),
              split = "_",
              fixed = TRUE
            )[[1L]][[1L]]

            if (!tmp %in% outkeysWithMsg) {
              outkeysWithMsg <- c(outkeysWithMsg, tmp)
              resTestRuns[k0, "MessageRun"] <- appendToMessage(
                hasMsg = resTestRuns[k0, "MessageRun"],
                newMsg = msg
              )
            }
          }
        }

        #--- ....**** Compare select runs for equality to references ------
        if (doFullEquality) {
          checkMethod <- paste0(checkMethod, "+equal")

          msg <- compareEqualityNCs(
            dir1 = dir_refOutput[[refName]],
            dir2 = dir_testRunOutput,
            tolerance = testTolerance,
            cache1 = cacheRef,
            cache2 = cacheOut
          )

          if (!isTRUE(msg)) {
            resTestRuns[k0, "MessageRun"] <- appendToMessage(
              hasMsg = resTestRuns[k0, "MessageRun"],
              newMsg = toString(unlist(msg))
            )
            ok <- FALSE
          }
        }

        #--- ....**** Compare inputs of type NC_FLOAT with NC_DOUBLE ------
        # The same testRun, but with all inputs of type NC_FLOAT converted to
        # NC_DOUBLE (an exact conversion), must produce equal output
        if (hasFloatInputs) {
          dir_testRunDouble <- paste0(dir_testRun, "-inputsAsDouble")
          unlink(dir_testRunDouble, recursive = TRUE)

          stopifnot(
            copyDir(
              from = testRunsTemplates[[kt]],
              to = dir_testRunDouble
            ),
            convertFloatInputsToDouble(dir_testRunDouble)
          )

          resDouble <- runTestRun(dir_testRunDouble)

          msg <- if (is.null(resDouble[["msg"]])) {
            compareEqualityNCs(
              dir1 = file.path(dir_testRunDouble, "Output"),
              dir2 = dir_testRunOutput,
              tolerance = testTolerance,
              cache2 = cacheOut
            )
          } else {
            resDouble[["msg"]]
          }

          if (!isTRUE(msg)) {
            resTestRuns[k0, "MessageRun"] <- appendToMessage(
              hasMsg = resTestRuns[k0, "MessageRun"],
              newMsg = paste(
                "Inputs as NC_DOUBLE:",
                toString(unlist(msg))
              )
            )
            ok <- FALSE
          }
        }

        #--- Update test results
        resTestRuns[k0, "CompToRef"] <- paste(
          paste0(
            checkMethod,
            if (hasFloatInputs) "+asDouble",
            ":"
          ),
          if (ok) "ok" else "failed"
        )
      } else {
        resTestRuns[k0, "CompToRef"] <- "no reference"
      }

      #--- ....*** Compare daily weather between input/output ------
      # This section checks values only for the example site
      # (no nc weather inputs: "txt"; weather not from inputs: "wGen*")
      if (
        any(
          listTestRuns[k0, "inWeather"] %in% c("wGen", "wGenNC", "txt"),
          identical(tolower(listTestRuns[k0, "packOutput"]), "yes")
        )
      ) {
        resTestRuns[k0, "CompToWeather"] <- "skipped"
      } else {
        intsv <- utils::read.delim(
          file.path(dir_testRun, "Input_nc", "SW2_netCDF_input_variables.tsv"),
          check.names = FALSE
        )

        listCompToWeather <- list(
          tasmax = list(
            input = listInputWeather("temp_max", intsv, dir_testRun),
            output = listOutputWeather("tasmax", "TEMP", dir_testRunOutput)
          ),
          tasmin = list(
            input = listInputWeather("temp_min", intsv, dir_testRun),
            output = listOutputWeather("tasmin", "TEMP", dir_testRunOutput)
          ),
          pr = list(
            input = listInputWeather("ppt", intsv, dir_testRun),
            output = listOutputWeather("pr", "PRECIP", dir_testRunOutput)
          )
        )

        ok <- TRUE

        for (kr in seq_along(listCompToWeather)) {
          msg <- try(
            compareNCWeather(
              input = listCompToWeather[[kr]][["input"]],
              output = listCompToWeather[[kr]][["output"]],
              idExampleSite = idSimExampleSite,
              simStartDoy = listTestRuns[k0, "simStartDoy"],
              tolerance = sqrt(.Machine[["double.eps"]])
            ),
            silent = TRUE
          )

          thisok <- !inherits(msg, "try-error") && !nzchar(msg)
          ok <- ok && thisok

          if (!thisok && nzchar(msg)) {
            resTestRuns[k0, "MessageRun"] <- appendToMessage(
              hasMsg = resTestRuns[k0, "MessageRun"],
              newMsg = msg
            )
          }
        }

        resTestRuns[k0, "CompToWeather"] <- if (ok) "ok" else "failed"
      }
    }
  }

  resTestRuns[k0, , drop = FALSE]
}

#' Execute and check one testRun; catch errors and collect warnings
#'
#' @return A list with the completed row `k0` of `resTestRuns` and warnings.
tryTestRun <- function(k0) {
  recorded <- new.env(parent = emptyenv())
  assign("warnings", character(0L), envir = recorded)

  row <- withCallingHandlers(
    try(checkTestRun(k0), silent = TRUE),
    warning = function(w) {
      assign(
        "warnings",
        c(recorded[["warnings"]], conditionMessage(w)),
        envir = recorded
      )
      invokeRestart("muffleWarning")
    }
  )

  list(row = row, warnings = recorded[["warnings"]])
}

if (nJobs > 1L) {
  # Forked processes inherit initialized netCDF libraries and references
  hasTemplate <- testRunTags %in% basename(testRunsTemplates)

  if (any(hasTemplate)) {
    list.files(
      testRunsTemplates,
      pattern = ".nc$",
      full.names = TRUE,
      recursive = TRUE
    )[[1L]] |>
      initializeNCLibraries()
  }

  for (fn in unlist(fnames_ref)) {
    readAllNC(fn, cache = cacheRef)
  }
}

#--- Loop over testRuns ------
recorded <- new.env(parent = emptyenv())
assign("res", resTestRuns, envir = recorded)
assign("warnings", character(0L), envir = recorded)

runJobs(
  n = nTestRuns,
  fun = tryTestRun,
  jobs = nJobs,
  onResult = function(k0, x) {
    res <- recorded[["res"]]

    if (is.data.frame(x[["row"]])) {
      res[k0, ] <- x[["row"]]
    } else {
      # Error during the check or forked process died
      res[k0, "Expectation"] <- tolower(listTestRuns[k0, "expectation"])
      res[k0, "CheckRun"] <- "failed"
      res[k0, "MessageRun"] <- paste(
        "Check did not complete:",
        if (is.null(x[["row"]])) {
          "process died."
        } else {
          trimws(as.character(x[["row"]]))
        }
      )
    }

    assign("res", res, envir = recorded)
    assign(
      "warnings",
      c(recorded[["warnings"]], x[["warnings"]]),
      envir = recorded
    )

    # Test runs without template are listed below
    if (!is.na(res[k0, "Expectation"])) {
      printReportRow(res[k0, vars_report], colored = hasCCLI)
    }
  }
)

resTestRuns <- recorded[["res"]]

cat("\n")


#--- * Test runs without template (e.g., missing external weather) ------
ids <- which(is.na(resTestRuns[["Expectation"]]))
if (length(ids) > 0L) {
  cat(
    "Not run because of missing templates:",
    toString(resTestRuns[ids, "TestNameShort"]),
    fill = TRUE
  )
  cat("\n")
}


if (length(recorded[["warnings"]]) > 0L) {
  cat("Warnings produced by R while checking (count: message):", fill = TRUE)
  tmp <- table(recorded[["warnings"]])
  cat(paste0("* ", tmp, ": ", names(tmp)), sep = "\n")
  cat("\n")
}


#------ . ------
#------ Finalize test outcome report ------
res <- resTestRuns

ids_failed <- c(
  grep("failed", res[["CheckRun"]], fixed = TRUE),
  grep("failed", res[["CompToRef"]], fixed = TRUE),
  grep("failed", res[["CompToWeather"]], fixed = TRUE),
  which(
    res[["Expectation"]] == "success" & res[["CompToRef"]] == "missing"
  )
) |>
  unique() |>
  sort()


#--- * Warning details ------
if (reportWarnings) {
  # Identify successful testRuns with warning messages
  ids_failedOrError <- c(ids_failed, which(res[["Expectation"]] == "error"))
  ids_withMsg <- which(nzchar(res[["MessageRun"]]))
  ids_okWithMsg <- setdiff(ids_withMsg, ids_failedOrError)

  if (length(ids_okWithMsg) > 0L) {
    msg <- "Messages produced by successful tests:"
    cat(if (hasCCLI) cli::style_bold(msg) else msg, fill = TRUE)

    for (kr in ids_okWithMsg) {
      tmp <- paste0(
        "* ",
        res[kr, "TestName"],
        paste0("\n\t** Messages: ", res[kr, "MessageRun"]),
        "\n"
      )

      cat(tmp, fill = TRUE)
    }
  }
}


#--- * Failures details ------
if (length(ids_failed) > 0L) {
  msg <- "Failed tests:"
  cat(if (hasCCLI) cli::style_bold(msg) else msg, fill = TRUE)

  for (kr in ids_failed) {
    tmp <- paste0(
      "* ",
      res[kr, "TestName"],
      "\n\t** Check: ",
      res[kr, "CheckRun"],
      " -- expected outcome (",
      res[kr, "Expectation"],
      ")",
      "\n\t** Comparison to reference: ",
      res[kr, "CompToRef"],
      "\n\t** Comparison to weather inputs: ",
      res[kr, "CompToWeather"]
    )

    if (hasCCLI) {
      tmp <- colorTestReport(tmp)
    }

    tmp <- paste0(
      tmp,
      if (nzchar(res[kr, "MessageRun"])) {
        paste0("\n\t** Messages: ", res[kr, "MessageRun"])
      },
      "\n"
    )

    cat(tmp, fill = TRUE)
  }
}

#------ . ------
