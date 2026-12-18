#------------------------------------------------------------------------------#
# Create missing nc-based SOILWAT2 reference runs
#
# This is based on the "example" run (tests/example):
#   inputs (other than the domain) are all from text files;
#   the domain uses the netCDF "domain.nc"
#
# Run this script as follows (command-line arguments are optional)
# ```
#   Rscript \
#       Rscript__ncTestRuns_00_createReferenceRun.R \
#       --path-to-ncTestRuns=<...> \
#       --path-to-sw2=<...> \
#       --swMode=<...> \
#       --ntasks=<...> \
#       --path-to-references=<...> \
#       --listMissing
# ```
#
# Existing, complete reference runs are kept. A reference run is created in a
# temporary folder "<reference>.tmp" that is renamed only after success;
# the temporary folder of a failed run remains available for inspection.
#
# With `--listMissing`, the script prints the names of missing (or incomplete)
# reference runs, one per line, and exits without creating them.
#------------------------------------------------------------------------------#

#------ Requirements ------

#------ . ------
#------ Grab command line arguments (if any)
args <- commandArgs(trailingOnly = TRUE)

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


listMissing <- "--listMissing" %in% args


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

dir_refRunTemplate <- file.path(dir_prj, "..", "..", "tests", "example")
stopifnot(dir.exists(dir_refRunTemplate))

dir_dataraw <- file.path(dir_prj, "data-raw")
stopifnot(dir.exists(dir_dataraw))

dir_R <- file.path(dir_prj, "R")
stopifnot(dir.exists(dir_R))


#------ . ------
#------ Load functions ------
copyDir <- NULL
toggleNCInputTSV <- NULL
setTxtInput <- NULL
runSW2 <- NULL
getSW2WeekLength <- NULL
readLogExclusionPatterns <- NULL
readLogMessages <- NULL
isReferenceComplete <- NULL
createTestWeather <- NULL
writeTestWeatherTxt <- NULL

res <- lapply(
  list.files(path = dir_R, pattern = ".R$", full.names = TRUE),
  source
)


#------ . ------
#------ Length of output week of SOILWAT2 ------
# The example inputs of the weather generator ("mkv_covar.in") provide
# 7-day weeks; SOILWAT2 compiled with other week lengths fails to read them
wkdays <- getSW2WeekLength(fname_sw2)


#------ . ------
#------ Expected log messages ------
listExclusionPatterns <- readLogExclusionPatterns(
  file.path(dir_dataraw, "logfileExclusionPatterns.txt")
)

# Reference runs use monthly shortwave radiation from "climate.in".
# Do not add this pattern to "logfileExclusionPatterns.txt": testRuns read
# these values from netCDF, i.e., the warning identifies a faulty testRun
patternMonthlyRSDS <- paste0(
  "Mean monthly shortwave radiation is used, but variable ",
  "'shortWaveRad' of input group 'inClimate' is not read from netCDF"
)


#------ . ------
#------ Create reference runs ------

implementedReferences <- c(
  "example",
  "example-wGen",
  "example-spinup",
  "example-spinup-slowDyn",
  "example-spinup-slowDyn-unlimitedTime",
  "example-spinup-dynTsoil",
  "example-spinup-startDoy100",
  "example-monthlyRSDS",
  "example-dailyHURS-missingTemp-imputeLOCF",
  "example-dailyHUSS"
)


#--- * Specifications of test runs ------
listTestRuns <- utils::read.csv(
  file = file.path(dir_dataraw, "metadata_testRuns.csv")
)

refRuns <- unique(listTestRuns[["reference"]])
stopifnot(refRuns %in% implementedReferences)

# Until we provide weather generator inputs for 5-day weeks,
# expect the weather generator-based reference runs to fail
expectFailures <- wkdays != 7L & grepl("wGen", refRuns, fixed = TRUE)


#--- * Identify missing reference runs ------
dir_finalRefRuns <- file.path(dir_prj, "..", "..", path_refFolder, refRuns)

isMissing <- !mapply(
  isReferenceComplete,
  path_run = dir_finalRefRuns,
  expectFailure = expectFailures
)

if (listMissing) {
  writeLines(refRuns[isMissing])
  quit(status = 0L)
}

refRuns <- refRuns[isMissing]
expectFailures <- expectFailures[isMissing]
dir_finalRefRuns <- dir_finalRefRuns[isMissing]

# Temporary folders: failed or interrupted runs are not mistaken for references
dir_refRuns <- paste0(dir_finalRefRuns, ".tmp")


for (k0 in seq_along(dir_refRuns)) {
  #--- * Create temporary run from reference template ------
  unlink(dir_refRuns[[k0]], recursive = TRUE)
  dir.create(dir_refRuns[[k0]], recursive = TRUE, showWarnings = FALSE)

  stopifnot(
    copyDir(
      from = file.path(dir_refRunTemplate, "Input"),
      to = file.path(dir_refRuns[[k0]], "Input")
    ),
    copyDir(
      from = file.path(dir_refRunTemplate, "Input_nc"),
      to = file.path(dir_refRuns[[k0]], "Input_nc")
    ),
    file.copy(
      from = file.path(dir_refRunTemplate, "files.in"),
      to = dir_refRuns[[k0]]
    )
  )

  #--- * Turn off nc-inputs (all except domain) ------
  fname_ncintsv <- file.path(
    dir_refRuns[[k0]],
    "Input_nc",
    "SW2_netCDF_input_variables.tsv"
  )

  toggleNCInputTSV(
    filename = fname_ncintsv,
    inkeys = "all",
    sw2vars = NULL,
    value = 0L
  )

  toggleNCInputTSV(
    filename = fname_ncintsv,
    inkeys = c("inDomain", "inSpatial"),
    sw2vars = NULL,
    value = 1L
  )

  #--- * Turn on weather generator (wGen) ------
  if (grepl("wGen", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "weathsetup.in")
    setTxtInput(
      filename = fname,
      tag = "# 0 = use historical data only$",
      value = 2L,
      classic = TRUE
    )
  }

  #--- * Turn on mean monthly shortwave radiation (monthlyRSDS) ------
  # and turn off cloud cover inputs (cloud cover is estimated from
  # shortwave radiation)
  if (grepl("monthlyRSDS", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "weathsetup.in")
    setTxtInput(
      filename = fname,
      tag = "# Mean monthly downward surface shortwave radiation",
      value = 1L,
      classic = TRUE
    )
    setTxtInput(
      filename = fname,
      tag = "# Mean monthly sky cover$",
      value = 0L,
      classic = TRUE
    )
  }

  #--- * Modified daily weather (dailyHURS, dailyHUSS, missingTemp) ------
  # Same weather as testRuns (script 01): daily relative humidity ("hurs")
  # or specific humidity ("huss") instead of mean monthly relative humidity;
  # missing air temperature on a few days (see `getMissingTempDays()`)
  refName <- basename(dir_refRuns[[k0]])
  dailyHumidity <- if (grepl("dailyHURS", refName, fixed = TRUE)) {
    "hurs"
  } else if (grepl("dailyHUSS", refName, fixed = TRUE)) {
    "huss"
  } else {
    "no"
  }
  missingTemp <- if (grepl("missingTemp", refName, fixed = TRUE)) {
    "yes"
  } else {
    "no"
  }

  if (!identical(dailyHumidity, "no") || identical(missingTemp, "yes")) {
    stopifnot(requireNamespace("rSOILWAT2", quietly = TRUE))
    swin <- rSOILWAT2::sw_exampleData

    xweather <- rSOILWAT2::dbW_weatherData_to_dataframe(
      swin@weatherHistory
    ) |>
      rSOILWAT2::dbW_convert_to_GregorianYears() |>
      as.data.frame() |>
      createTestWeather(
        dailyHumidity = dailyHumidity,
        missingTemp = missingTemp,
        elevation = swin@site@IntrinsicSiteParams[["Altitude"]]
      )

    writeTestWeatherTxt(
      xweather,
      path = file.path(dir_refRuns[[k0]], "Input", "data_weather")
    )

    fname <- file.path(dir_refRuns[[k0]], "Input", "weathsetup.in")

    if (!identical(dailyHumidity, "no")) {
      setTxtInput(
        filename = fname,
        tag = switch(
          EXPR = dailyHumidity,
          hurs = "# Relative humidity \\[\\%\\]$",
          huss = "# Specific humidity \\[g kg-1\\]$"
        ),
        value = 1L,
        classic = TRUE
      )
      setTxtInput(
        filename = fname,
        tag = "# Mean monthly relative humidity$",
        value = 0L,
        classic = TRUE
      )
    }
  }

  #--- * Impute missing weather with LOCF (imputeLOCF) ------
  if (grepl("imputeLOCF", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "weathsetup.in")
    setTxtInput(
      filename = fname,
      tag = "# 0 = use historical data only$",
      value = 3L,
      classic = TRUE
    )
  }

  #--- * Turn on spinup ------
  # Same spin-up settings as testRuns (script 01)
  if (grepl("spinup", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "domain.in")
    spinupParam <- getSpinupParam()
    for (tag in names(spinupParam)) {
      setTxtInput(
        filename = fname,
        tag = tag,
        value = spinupParam[[tag]],
        classic = FALSE
      )
    }
  }

  #--- * Delay start (and output) to day of year 100 ------
  if (grepl("startDoy100", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "domain.in")
    setTxtInput(
      filename = fname,
      tag = "StartDoy",
      value = 100L,
      classic = FALSE
    )
  }

  #--- * Turn on (slow) dynamics ----
  # "slowDyn": soil temperature boundary, albedo, and vegetation;
  # "dynTsoil": soil temperature boundary only
  # (see columns "dynTsoilBoundary", "dynAlbedo", "dynVegetation" of
  # "metadata_testRuns.csv")
  hasSlowDyn <- grepl("slowDyn", basename(dir_refRuns[[k0]]), fixed = TRUE)
  hasDynTsoil <- hasSlowDyn ||
    grepl("dynTsoil", basename(dir_refRuns[[k0]]), fixed = TRUE)

  if (hasDynTsoil) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "siteparam.in")
    setTxtInput(
      filename = fname,
      tag = "# Method for soil temperature at maximum depth:$",
      value = 1L,
      classic = TRUE
    )
    setTxtInput(
      filename = fname,
      tag = "# constant soil temperature \\(Celsius\\) at the lower boundary",
      value = 999, # junk value
      classic = TRUE
    )
  }

  if (hasSlowDyn) {
    fname <- file.path(dir_refRuns[[k0]], "Input", "siteparam.in")
    setTxtInput(
      filename = fname,
      tag = "# method for surface albedo",
      value = 1, # albedoDynamic1
      classic = TRUE
    )

    fname <- file.path(dir_refRuns[[k0]], "Input", "veg.in")
    setTxtInput(
      filename = fname,
      tag = "# 0 - Use composition and biomass inputs from veg.in or veg.nc$",
      value = 2L,
      classic = TRUE
    )
  }

  #--- * Use infinite output stride and allow to expand time dimension ------
  if (grepl("unlimitedTime", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
    fname <- file.path(dir_refRuns[[k0]], "Input_nc", "desc_nc.in")
    setTxtInput(
      filename = fname,
      tag = "strideOutYears",
      value = "Inf"
    )
    setTxtInput(
      filename = fname,
      tag = "trimOutputToSimulationTime",
      value = 0L # use full output stride, don't trim output to simulation time
    )
    setTxtInput(
      filename = fname,
      tag = "enableExpandedSimulationTime",
      value = 1L # allow to expand simulation time
    )
  }

  #--- * Execute refRun ------
  res <- runSW2(
    sw2 = fname_sw2,
    path_inputs = dir_refRuns[[k0]],
    mode = swMode,
    nTasks = nTasks,
    renameDomainTemplate = TRUE
  )

  logMessages <- readLogMessages(
    dir_refRuns[[k0]],
    exclusionPatterns = c(
      listExclusionPatterns,
      if (grepl("monthlyRSDS", basename(dir_refRuns[[k0]]), fixed = TRUE)) {
        patternMonthlyRSDS
      }
    )
  )

  isError <- grepl("ERROR:", x = logMessages, fixed = TRUE)

  if (expectFailures[[k0]]) {
    hasExpectedError <- any(
      isError & grepl("mkv_covar.in", x = logMessages, fixed = TRUE)
    )

    if (!hasExpectedError) {
      cat(
        "Reference run",
        shQuote(refRuns[[k0]]),
        "failed to produce the expected error for weeks of",
        wkdays,
        "days.",
        fill = TRUE
      )
      quit(status = 1L)
    }

    cat(
      "Reference run",
      shQuote(refRuns[[k0]]),
      "failed as expected:",
      "weather generator inputs require weeks of 7 days but SOILWAT2 uses",
      wkdays,
      "days.",
      fill = TRUE
    )
  } else if (!is.null(res[["msg"]]) || any(isError)) {
    cat(
      "Reference run",
      shQuote(refRuns[[k0]]),
      "failed.",
      fill = TRUE
    )
    cat("See", shQuote(dir_refRuns[[k0]]), fill = TRUE)
    writeLines(c(res[["msg"]], logMessages))
    quit(status = 1L)
  } else if (length(logMessages) > 0L) {
    # Unexpected warnings are reported but are not failures
    cat(
      "Reference run",
      shQuote(refRuns[[k0]]),
      "succeeded with messages:",
      fill = TRUE
    )
    writeLines(logMessages)
  }

  #--- * Make completed reference run available ------
  unlink(dir_finalRefRuns[[k0]], recursive = TRUE)
  stopifnot(
    file.rename(from = dir_refRuns[[k0]], to = dir_finalRefRuns[[k0]])
  )
}

#------ . ------
