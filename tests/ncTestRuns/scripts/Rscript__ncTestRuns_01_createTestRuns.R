#------------------------------------------------------------------------------#
# Create a set of nc-based SOILWAT2 test runs
#
#   * Comprehensive set of spatial configurations of simulation domains and
#     input netCDFs (see tests/ncTestRuns/data-raw/metadata_testRuns.csv)
#   * (if available) Runs with daily inputs from external data sources
#     including Daymet, gridMET, and MACAv2METDATA
#   * One site/grid cell in the simulation domain is set up to correspond
#     to the reference run (which is equal to the "example" at tests/example);
#     the output of that site/grid cell is compared against the reference output
#
#
# Run this script as follows (command-line arguments are optional)
# ```
#   Rscript \
#       Rscript__ncTestRuns_01_createTestRuns.R \
#       --path-to-ncTestRuns=<...> \
#       --path-to-sw2=<...> \
#       --swMode=<...> \
#       --testRuns=<...>
# ```
#------------------------------------------------------------------------------#

#------ Requirements ------
stopifnot(
  requireNamespace("RNetCDF", quietly = TRUE),
  requireNamespace("sf", quietly = TRUE),
  requireNamespace(
    "rSW2st",
    versionCheck = list(op = ">=", version = "0.3.3"),
    quietly = TRUE
  ),
  requireNamespace("rSOILWAT2", quietly = TRUE),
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


dir_dataraw <- file.path(dir_prj, "data-raw")
stopifnot(dir.exists(dir_dataraw))

dir_swex <- file.path(dir_prj, "..", "example")
stopifnot(dir.exists(dir_swex))

dir_swintxt <- file.path(dir_swex, "Input")
stopifnot(dir.exists(dir_swintxt))

dir_swinnc <- file.path(dir_swex, "Input_nc")
stopifnot(dir.exists(dir_swinnc))

dir_R <- file.path(dir_prj, "R")
stopifnot(dir.exists(dir_R))

dir_results <- file.path(dir_prj, "results")
dir.create(dir_results, recursive = TRUE, showWarnings = FALSE)

dir_domainTemplates <- file.path(dir_results, "domainTemplates")
dir.create(dir_domainTemplates, recursive = TRUE, showWarnings = FALSE)

dir_testRunsTemplates <- file.path(dir_results, "testRunsTemplates")
dir.create(dir_testRunsTemplates, recursive = TRUE, showWarnings = FALSE)


#------ . ------
#------ Load functions ------
replaceOldNames <- NULL
valueEarlyEndDate <- NULL
toggleNCInputTSV <- NULL
countDims <- NULL
countRuns <- NULL
exampleSite <- NULL
locateExampleSite <- NULL
getRunIDs <- NULL
copyInputTemplateNC <- NULL
setStorageNC <- NULL
copySW2Example <- NULL
createTestRunSoils <- NULL
createTestRunData <- NULL
varySoilThicknessArray <- NULL
calcDepthArrayFromThickness <- NULL
getCRSParam <- NULL
readTSV <- NULL
runSW2 <- NULL
detectMPIExecutor <- NULL
setNCOutputTSV <- NULL
setNCInputTSV <- NULL
modifyNCUnitsTSV <- NULL
getModifiedNCUnits <- NULL
setTxtInput <- NULL
writeTSV <- NULL
createTestWeather <- NULL
setTxtClimate <- NULL
parseTestRuns <- NULL

res <- lapply(
  list.files(path = dir_R, pattern = ".R$", full.names = TRUE),
  source
)

mpiExecutor <- if (identical(swMode, "mpi")) detectMPIExecutor()


#------ . ------
#------ Load data ------

#--- * Specifications of test runs ------
listTestRuns <- utils::read.csv(
  file = file.path(dir_dataraw, "metadata_testRuns.csv")
)

stopifnot(anyDuplicated(listTestRuns[["testrun"]]) == 0L)

# Slow dynamics are set separately, so that each option that selects cached
# state variables (see `SW_NCIN_handle_cache_vals()`) can be tested alone:
#   * dynTsoilBoundary: soil temperature at maximum depth from the long-term
#     mean air temperature (methodMaxDepthSoilTemperature = 1)
#   * dynAlbedo: dynamic surface albedo (methodAlbedo = 1)
#   * dynVegetation: dynamic vegetation (veg_method = 2)
stopifnot(
  vapply(
    listTestRuns[c("dynTsoilBoundary", "dynAlbedo", "dynVegetation")],
    function(x) all(x %in% c("yes", "no")),
    FUN.VALUE = NA
  )
)

# Daily weather inputs ("inWeather"):
#   * "sw2": example weather from nc
#   * "wGen": weather generator only, no nc weather variable
#   * "wGenNC": weather generator only, nc weather variables active
#   * "txt": daily weather from the txt files of the example
#   * "gridMET", "MACAv2METDATA", "Daymet": external datasets
# Modified weather of "sw2" and "wGenNC" (see `createTestWeather()`):
#   * dailyHumidity: "no", "hurs" (relative humidity), or
#     "huss" (specific humidity), which replace mean monthly relative humidity
#   * missingTemp: missing air temperature on a few days ("yes", "no")
# Other settings:
#   * imputeWeather: method to impute missing weather (`NA`: as example)
#   * ncInputsOff: ";"-separated input keys whose nc inputs are turned off
#     after the testRun is set up (inputs from txt files instead), or `NA`
#   * txtClimateDiffers: "yes" sets mean monthly cloud cover, wind speed, and
#     relative humidity of `climate.in` to values that differ from the
#     nc climate inputs of the example site
hasModifiedWeather <- listTestRuns[["dailyHumidity"]] != "no" |
  listTestRuns[["missingTemp"]] != "no"

stopifnot(
  listTestRuns[["inWeather"]] %in%
    c("sw2", "wGen", "wGenNC", "txt", "gridMET", "MACAv2METDATA", "Daymet"),
  listTestRuns[["dailyHumidity"]] %in% c("no", "hurs", "huss"),
  listTestRuns[["missingTemp"]] %in% c("yes", "no"),
  listTestRuns[["txtClimateDiffers"]] %in% c("yes", "no"),
  # Modified weather is implemented for nc weather of the example
  !hasModifiedWeather | listTestRuns[["inWeather"]] %in% c("sw2", "wGenNC")
)

nTotalTestRuns <- nrow(listTestRuns)

ids <- which(
  listTestRuns[["testrun"]] %in%
    parseTestRuns(reqTestRuns, available = listTestRuns[["testrun"]])
)
listTestRuns <- listTestRuns[ids, , drop = FALSE]

#--- Domain size
listTestRuns[["nDomDims"]] <- countDims(
  domSizes = listTestRuns[["domainSize"]],
  isGridded = listTestRuns[["domainType"]] == "xy"
)

listTestRuns[["nDomRuns"]] <- countRuns(listTestRuns[["nDomDims"]])

#--- Input size
listTestRuns[["nInputDims"]] <- countDims(
  domSizes = listTestRuns[["inputSize"]],
  isGridded = listTestRuns[["inputType"]] == "xy"
)

listTestRuns[["nInputRuns"]] <- countRuns(listTestRuns[["nInputDims"]])


#--- Domain CRS
sw_crs <- list(
  geographic = list(
    crs = sf::st_crs("WGS84"),
    grid_mapping_name = "latitude_longitude",
    long_name = "WGS84",
    datum = "WGS84"
  ),
  # Daymet
  projected = list(
    crs = sf::st_crs(
      paste(
        "+proj=lcc +lat_1=25 +lat_2=60 +x_0=0 +y_0=0 +lat_0=42.5 +lon_0=-100",
        "+a=6378137 +f=0.00335281066474748 +pm=0 +no_defs +units=m"
      )
    ),
    grid_mapping_name = "lambert_conformal_conic",
    long_name = "North American Daymet",
    datum = "WGS84"
  )
)

sw_xyvars <- list(
  site = "site",
  geographic = c("lon", "lat"),
  projected = c("x", "y")
)


#--- Domain sites and bounding box

# Grid layouts: offsets of sites/grid cells from the example site
# (in units of the resolution `res_xy`)
#   * "3x2" (default, 6 sites/locations):
#       * include the location used by SOILWAT2/test/example
#       * sites are organized on a regular grid
#       * span 4 gridmet and 4 daymet cells
#   * "5x4" (20 sites/locations): "3x2" surrounded by one ring of cells,
#     i.e., an input grid with interior cells
gridLayouts <- list(
  "3x2" = list(x = -1L:1L, y = -1L:0L),
  "5x4" = list(x = -2L:2L, y = -2L:1L)
)

# Grid layout of a domain or input size (default "3x2")
gridLayoutOf <- function(size) {
  if (size %in% names(gridLayouts)) size else "3x2"
}

sw_examplesite <- lapply(
  sw_crs,
  function(x) exampleSite(x[["crs"]])
)

res_xy <- list(
  geographic = c(0.0072932096, 0.0077086729),
  projected = c(600L, 900L)
)

# Sites, example site, and grid cells for each grid layout and CRS
sw_layouts <- lapply(
  gridLayouts,
  function(layout) {
    sites <- lapply(
      stats::setNames(nm = names(sw_crs)),
      function(gm) {
        swesc <- sf::st_coordinates(sw_examplesite[[gm]])
        expand.grid(
          x = swesc[1L, 1L] + layout[["x"]] * res_xy[[gm]][[1L]],
          y = swesc[1L, 2L] + layout[["y"]] * res_xy[[gm]][[2L]]
        ) |>
          data.matrix() |>
          sf::st_multipoint() |>
          sf::st_sfc(crs = sw_crs[[gm]][["crs"]]) |>
          sf::st_cast(to = "POINT")
      }
    )

    list(
      sites = sites,
      es = lapply(
        sites,
        locateExampleSite
      ),
      grids = lapply(
        stats::setNames(nm = names(sites)),
        function(gm) {
          sf::st_make_grid(
            sites[[gm]],
            cellsize = res_xy[[gm]],
            offset = sf::st_bbox(sites[[gm]])[c("xmin", "ymin")] -
              res_xy[[gm]] / 2.0,
            what = "polygons",
            n = lengths(layout)
          )
        }
      )
    )
  }
)


#--- * Description of external weather datasets ------
inputWeatherTSV <- readTSV(
  filename = file.path(dir_dataraw, "metadata_weatherDatasets.tsv")
)

hasWeather <- vapply(
  unique(listTestRuns[["inWeather"]]),
  function(wd) {
    if (wd %in% c("sw2", "wGen", "wGenNC", "txt")) {
      TRUE
    } else {
      tmp <- list.files(
        path = file.path(dir_dataraw, "inWeather", wd, "data"),
        pattern = ".nc$",
        full.names = TRUE
      )
      length(tmp) >= 3L # at least tasmax, tasmin, pr
    }
  },
  FUN.VALUE = NA
)


#--- * Units of SOILWAT2 example inputs ------
unitsOfSOILWAT2ExampleInputs <- readTSV(
  filename = file.path(dir_dataraw, "unitsOfSOILWAT2ExampleInputs.tsv")
)


#--- * SOILWAT2 ------
vSW2 <- try(
  suppressWarnings(
    system2(
      command = "git",
      args = "describe --abbrev=7 --dirty --always --tags",
      stdout = TRUE,
      stderr = TRUE
    )
  ),
  silent = TRUE
)

vSW2 <- if (
  !inherits(vSW2, "try-error") &&
    (attr(vSW2, "status") == 0L || is.null(attr(vSW2, "status")))
) {
  as.character(vSW2)
} else {
  ""
}


swin <- rSOILWAT2::sw_exampleData

pfts <- c("treeNL", "treeBL", "shrub", "forbs", "grassC3", "grassC4")
npfts <- length(pfts)
oldPfts0 <- c("tree", "shrub", "forbs", "grass")
oldPfts1 <- c("Tree", "Shrub", "Forb", "Grass")
oldPfts2 <- c("Trees", "Shrubs", "Forbs", "Grasses")

veg_params <- c("fCover", "litter", "biomass", "pct_live", "lai_conv")

soilsDefault <- swin@soils@Layers
if ("transpTree_frac" %in% colnames(soilsDefault)) {
  # Update pft-related names with SOILWAT2 v8.3.0
  colnames(soilsDefault) <- replaceOldNames(
    colnames(soilsDefault),
    newNames = paste0("trco", oldPfts0, "_frac"),
    oldNames = paste0("transp", oldPfts1, "_frac")
  )
}

# Calculate SWRCp for "Campbell1974" with PTF "Cosby1984AndOthers"
pSWRCDefault <- rSOILWAT2::ptf_estimate(
  sand = soilsDefault[, "sand_frac"],
  clay = soilsDefault[, "clay_frac"],
  fcoarse = soilsDefault[, "gravel_content"],
  swrc_name = rSOILWAT2::swSite_SWRCflags(swin)[["swrc_name"]],
  ptf_name = rSOILWAT2::swSite_SWRCflags(swin)[["ptf_name"]]
)

nSoilLayersDefault <- nrow(soilsDefault)
hzthkDefault <- round(
  diff(c(0.0, soilsDefault[, "depth_cm", drop = TRUE])),
  digits = 0L
)

sweather <- list(
  standard = rSOILWAT2::dbW_weatherData_to_dataframe(swin@weatherHistory) |>
    rSOILWAT2::dbW_convert_to_GregorianYears()
)

sweather[["365_day"]] <- {
  ids366 <- which(sweather[["standard"]][["DOY"]] == 366L)
  sweather[["standard"]][-ids366, , drop = FALSE]
}

sweather[["366_day"]] <- {
  years <- unique(sweather[["standard"]][["Year"]])
  tmp <- array(
    dim = c(366L * length(years), ncol(sweather[["standard"]])),
    dimnames = list(NULL, colnames(sweather[["standard"]]))
  ) |>
    as.data.frame()

  tmp[["Year"]] <- rep(years, each = 366L)
  tmp[["DOY"]] <- rep(seq_len(366L), times = length(years))

  ids <- match(
    paste0(tmp[["Year"]], "-", tmp[["DOY"]]),
    paste0(
      sweather[["standard"]][["Year"]],
      "-",
      sweather[["standard"]][["DOY"]]
    ),
    nomatch = 0L
  )

  vars <- colnames(sweather[["standard"]])[-(1L:2L)]
  tmp[ids > 0L, vars] <- sweather[["standard"]][ids, vars, drop = FALSE]

  # Add extreme values for non-real 366th days
  tmp[ids == 0L, c("Tmax_C", "Tmin_C")] <- 50.0
  tmp[ids == 0L, "PPT_cm"] <- 50.0

  tmp
}

if (any(listTestRuns[["endEarlyWithLimitedForcing"]] == "yes")) {
  sweather[["standard-endEarlyWithLimitedForcing"]] <- {
    tmp <- sweather[["standard"]]
    earlyEndDate <- valueEarlyEndDate()
    ids <- which(
      tmp[["Year"]] >= earlyEndDate[["year"]] &
        tmp[["DOY"]] > earlyEndDate[["doy"]]
    )
    if (length(ids) > 0L) {
      tmp[-ids, , drop = FALSE]
    }
  }
}

ntime <- lapply(sweather, nrow)
nmonths <- 12L


#------ . ------
#------ Create nc-testRuns ------

#--- Loop over testRuns ------
pb <- utils::txtProgressBar(max = nrow(listTestRuns), style = 3L)

for (k0 in seq_len(nrow(listTestRuns))) {
  #------ . ------
  # Skip a testRun if weather inputs and no weather data available
  if (isFALSE(hasWeather[[listTestRuns[k0, "inWeather"]]])) {
    utils::setTxtProgressBar(pb, value = k0)
    next
  }

  #--- * Create testRun ------
  isSW2ExampleRun <- grepl(
    "dom-s-1-geog_in-s-geog-1",
    listTestRuns[k0, "tag"],
    fixed = TRUE
  )

  tagk <- paste0(
    "testRun-",
    formatC(listTestRuns[k0, "testrun"], width = 2L, flag = 0L),
    "__",
    listTestRuns[k0, "tag"]
  )

  dir_testRun <- file.path(dir_testRunsTemplates, tagk)

  #--- ..** Simulation domain ------
  domCRS <- listTestRuns[k0, "domainCRS"]

  kDomIsGridded <- switch(
    EXPR = listTestRuns[k0, "domainType"],
    xy = TRUE,
    s = FALSE,
    stop("Not implemented domainType ", listTestRuns[k0, "domainType"])
  )

  nDomDims <- listTestRuns[k0, "nDomDims"][[1L]]
  nDomRuns <- as.integer(listTestRuns[k0, "nDomRuns"])
  domLayout <- sw_layouts[[gridLayoutOf(listTestRuns[k0, "domainSize"])]]
  stopifnot(nDomRuns <= length(domLayout[["grids"]][[domCRS]]))

  ids <- getRunIDs(
    nRuns = nDomRuns,
    kcrs = domCRS,
    es = domLayout[["es"]],
    grids = domLayout[["grids"]]
  )

  domBB <- sf::st_bbox(domLayout[["grids"]][[domCRS]][ids, ])
  domSites <- sf::st_as_sf(domLayout[["sites"]][[domCRS]][ids, ])

  #--- ..** Shift domain location ------
  if (!anyNA(listTestRuns[k0, "domainShift"])) {
    tmp <- strsplit(
      as.character(listTestRuns[k0, "domainShift"]),
      split = ";",
      fixed = TRUE
    )
    domainShift <- rep_len(as.integer(tmp[[1L]]), 2L)
    stopifnot(length(domainShift) > 0L)

    domBB[["xmin"]] <- domBB[["xmin"]] + domainShift[[1L]]
    domBB[["xmax"]] <- domBB[["xmax"]] + domainShift[[1L]]
    domBB[["ymin"]] <- domBB[["ymin"]] + domainShift[[2L]]
    domBB[["ymax"]] <- domBB[["ymax"]] + domainShift[[2L]]

    tmp_crs <- sf::st_crs(domSites)
    sf::st_geometry(domSites) <- sf::st_geometry(domSites) + domainShift
    sf::st_crs(domSites) <- tmp_crs
  }

  #--- ..** Input domain ------
  #--- ....*** Spatial dimensions ------
  inputSpDims <- listTestRuns[k0, "nInputDims"][[1L]]
  names(inputSpDims) <- switch(
    EXPR = listTestRuns[k0, "inputType"],
    xy = sw_xyvars[[listTestRuns[k0, "inputCRS"]]],
    s = sw_xyvars[["site"]],
    stop("Not implemented inputType ", listTestRuns[k0, "inputType"])
  )

  #--- ....*** Calendar ------
  calendar <- switch(
    EXPR = listTestRuns[k0, "calendarWeather"],
    "NA" = ,
    standard = "standard",
    noleap = "365_day",
    allleap = "366_day",
    stop(shQuote(listTestRuns[k0, "calendarWeather"]), " is not implemented.")
  )

  endForcing <- identical(listTestRuns[k0, "endEarlyWithLimitedForcing"], "yes")

  stopifnot(
    !endForcing ||
      (identical(listTestRuns[k0, "inWeather"], "sw2") &&
        identical(calendar, "standard"))
  )

  calendarForcing <- if (endForcing) {
    "standard-endEarlyWithLimitedForcing"
  } else {
    calendar
  }

  #--- ....*** Soils ------
  nExtraSoilLayers <- switch(
    EXPR = listTestRuns[k0, "inputSoilProfile"],
    standard = 0L,
    variableSoilLayerNumber = 2L,
    variableSoilLayerThickness = 2L,
    stop(shQuote(listTestRuns[k0, "inputSoilProfile"]), " is not implemented.")
  )

  nMaxSoilLayersTestRun <- nSoilLayersDefault + nExtraSoilLayers

  ids <- seq_len(nSoilLayersDefault)

  if (nExtraSoilLayers > 0L) {
    # Add two layers (here, repeat the two deepest layers)
    ids <- c(
      ids,
      nSoilLayersDefault +
        seq(from = 0L - nExtraSoilLayers + 1L, to = 0L, by = 1L)
    )
  }

  soilsTestRun <- soilsDefault[ids, , drop = FALSE]
  pSWRCTestRun <- pSWRCDefault[ids, , drop = FALSE]
  hzthkTestRun <- hzthkDefault[ids]

  #--- ....*** Overall dimensions and counts ------
  inDimCounts <- list(
    sp = inputSpDims,
    meteo = c(time = ntime[[calendarForcing]], inputSpDims),
    clim = c(time = nmonths, inputSpDims),
    soil = c(vertical = nMaxSoilLayersTestRun, inputSpDims),
    soilPFT1 = c(pft = 1L, vertical = nMaxSoilLayersTestRun, inputSpDims),
    climPFT = c(pft = npfts, time = nmonths, inputSpDims),
    vegPFT = c(pft = npfts, inputSpDims)
  )

  inDimPerms <- lapply(inDimCounts, seq_along)

  if (identical(listTestRuns[k0, "inputDimOrder"], "mix")) {
    # don't mix inDimCounts because we need to permutate arrays that
    # are set up in original dimension order
    set.seed(143L) # hand selected seed to produce "well" mixed permutations
    inDimPerms <- lapply(inDimPerms, sample)
  }

  inDimPermCounts <- mapply(
    function(x, p) x[p],
    inDimCounts,
    inDimPerms,
    SIMPLIFY = FALSE
  )

  inDimNames <- lapply(inDimPermCounts, names)

  #--- ....*** Identify example site among inputs ------
  inLayout <- sw_layouts[[gridLayoutOf(listTestRuns[k0, "inputSize"])]]
  inCRS <- listTestRuns[k0, "inputCRS"]
  ids <- getRunIDs(
    nRuns = as.integer(listTestRuns[k0, "nInputRuns"]),
    kcrs = inCRS,
    es = inLayout[["es"]],
    grids = inLayout[["grids"]]
  )
  inputSites <- sf::st_as_sf(inLayout[["sites"]][[inCRS]][ids, ])
  idInputExampleSite <- locateExampleSite(inputSites)
  stopifnot(length(idInputExampleSite) == 1L)

  #--- ....*** Variable soil layers (number and/or depth) ------
  hzthkArrayTestRun <- createTestRunSoils(
    soilData = hzthkTestRun,
    dims = inDimCounts[["soil"]],
    dimPermutation = inDimPerms[["soil"]],
    idExampleSite = idInputExampleSite,
    nSoilLayersExampleSite = nSoilLayersDefault,
    type = listTestRuns[k0, "inputSoilProfile"],
    mixNonExampleSiteValues = FALSE
  )

  if (
    identical(
      listTestRuns[k0, "inputSoilProfile"],
      "variableSoilLayerThickness"
    )
  ) {
    # Vary soil layer thickness of the first non-example site
    hzthkArrayTestRun <- varySoilThicknessArray(
      hzthkArrayTestRun,
      dims = inDimCounts[["soil"]],
      idExampleSite = idInputExampleSite
    )
  }

  hzdptArrayTestRun <- calcDepthArrayFromThickness(
    hzthkArray = hzthkArrayTestRun,
    dimPermCounts = inDimPermCounts[["soil"]]
  )

  #--- ..** Copy SOILWAT2/tests/example ------
  # Exclude all netCDF files
  # Replace an existing testRun template (domain templates are re-used)
  unlink(dir_testRun, recursive = TRUE)
  stopifnot(copySW2Example(from = dir_swex, to = dir_testRun))

  dir_testrun_swinnc <- file.path(dir_testRun, "Input_nc")
  stopifnot(dir.exists(dir_testrun_swinnc))

  #--- ..** Set input text files ------

  #--- ....*** Set domain.in ------
  fname <- file.path(dir_testRun, "Input", "domain.in")

  setTxtInput(
    filename = fname,
    tag = "Domain",
    value = listTestRuns[k0, "domainType"]
  )

  if (kDomIsGridded) {
    setTxtInput(filename = fname, tag = "nDimX", value = nDomDims[[1L]])
    setTxtInput(filename = fname, tag = "nDimY", value = nDomDims[[2L]])
  } else {
    setTxtInput(filename = fname, tag = "nDimS", value = nDomDims[[1L]])
  }

  setTxtInput(
    filename = fname,
    tag = "crs_bbox",
    value = switch(
      EXPR = domCRS,
      geographic = "WGS84",
      projected = "North American Daymet"
    )
  )
  setTxtInput(filename = fname, tag = "xmin_bbox", value = domBB[["xmin"]])
  setTxtInput(filename = fname, tag = "ymin_bbox", value = domBB[["ymin"]])
  setTxtInput(filename = fname, tag = "xmax_bbox", value = domBB[["xmax"]])
  setTxtInput(filename = fname, tag = "ymax_bbox", value = domBB[["ymax"]])

  setTxtInput(
    filename = fname,
    tag = "StartYear",
    value = listTestRuns[k0, "simStartYear"]
  )
  setTxtInput(
    filename = fname,
    tag = "EndYear",
    value = listTestRuns[k0, "simEndYear"]
  )

  #--- First day of output in the first year (StartDoy)
  if (isTRUE(listTestRuns[k0, "simStartDoy"] > 1L)) {
    setTxtInput(
      filename = fname,
      tag = "StartDoy",
      value = listTestRuns[k0, "simStartDoy"]
    )
  }

  #--- Spinup
  # Same spin-up settings as reference runs (script 00)
  if (identical(listTestRuns[k0, "spinup"], "yes")) {
    spinupParam <- getSpinupParam()
    for (tag in names(spinupParam)) {
      setTxtInput(
        filename = fname,
        tag = tag,
        value = spinupParam[[tag]]
      )
    }
  }

  #--- Early end date
  if (
    identical(listTestRuns[k0, "endEarly"], "yes") ||
      identical(listTestRuns[k0, "endEarlyWithLimitedForcing"], "yes")
  ) {
    earlyEndDate <- valueEarlyEndDate()
    stopifnot(identical(listTestRuns[k0, "simEndYear"], earlyEndDate[["year"]]))

    setTxtInput(
      filename = fname,
      tag = "EndDoy",
      value = earlyEndDate[["doy"]]
    )
  } else {
    earlyEndDate <- NULL
  }

  #--- ....*** Set desc_nc.in ------
  fname <- file.path(dir_testrun_swinnc, "desc_nc.in")

  setTxtInput(filename = fname, tag = "primary_crs", value = domCRS)

  setTxtInput(filename = fname, tag = "siteName", value = sw_xyvars[["site"]])

  setTxtInput(
    filename = fname,
    tag = "baseCalendarYear",
    value = as.integer(listTestRuns[k0, "baseCalendarYear"])
  )

  setTxtInput(
    filename = fname,
    tag = "geo_XAxisName",
    value = sw_xyvars[["geographic"]][[1L]]
  )
  setTxtInput(
    filename = fname,
    tag = "geo_YAxisName",
    value = sw_xyvars[["geographic"]][[2L]]
  )

  setTxtInput(
    filename = fname,
    tag = "proj_XAxisName",
    value = sw_xyvars[["projected"]][[1L]]
  )
  setTxtInput(
    filename = fname,
    tag = "proj_YAxisName",
    value = sw_xyvars[["projected"]][[2L]]
  )

  if (identical(domCRS, "projected")) {
    setTxtInput(
      filename = fname,
      tag = "proj_long_name",
      value = sw_crs[["projected"]][["long_name"]]
    )
    setTxtInput(
      filename = fname,
      tag = "proj_grid_mapping_name",
      value = sw_crs[["projected"]][["grid_mapping_name"]]
    )
    setTxtInput(
      filename = fname,
      tag = "proj_crs_wkt",
      value = sw_crs[["projected"]][["crs"]]$Wkt
    )
    setTxtInput(
      filename = fname,
      tag = "proj_semi_major_axis",
      value = as.numeric(sw_crs[["projected"]][["crs"]]$SemiMajor)
    )
    setTxtInput(
      filename = fname,
      tag = "proj_inverse_flattening",
      value = as.numeric(sw_crs[["projected"]][["crs"]]$InvFlattening)
    )
    setTxtInput(
      filename = fname,
      tag = "proj_datum",
      value = sw_crs[["projected"]][["datum"]]
    )
    setTxtInput(
      filename = fname,
      tag = "proj_units",
      value = units::deparse_unit(sw_crs[["projected"]][["crs"]]$ud_unit)
    )
    setTxtInput(
      filename = fname,
      tag = "proj_standard_parallel",
      value = getCRSParam(
        wkt = sw_crs[["projected"]][["crs"]],
        param = "standard_parallel"
      )
    )
    setTxtInput(
      filename = fname,
      tag = "proj_longitude_of_central_meridian",
      value = getCRSParam(
        wkt = sw_crs[["projected"]][["crs"]],
        param = "central_meridian"
      )
    )
    setTxtInput(
      filename = fname,
      tag = "proj_latitude_of_projection_origin",
      value = getCRSParam(
        wkt = sw_crs[["projected"]][["crs"]],
        param = "latitude_of_origin"
      )
    )
  }

  setTxtInput(
    filename = fname,
    tag = "strideOutYears",
    value = listTestRuns[k0, "outputStride"]
  )

  # "raiseEndTrimmed" and "raiseEndRenamed" require the default settings:
  # output files are trimmed and simulation time is not expanded
  doStopExtend <- !listTestRuns[k0, "StopExtend"] %in%
    c("no", "raiseEndTrimmed", "raiseEndRenamed")
  if (doStopExtend) {
    setTxtInput(
      filename = fname,
      tag = "enableExpandedSimulationTime",
      # 1: allow to expand simulation time; 0: default
      value = if (doStopExtend) 1L else 0L
    )

    setTxtInput(
      filename = fname,
      tag = "trimOutputToSimulationTime",
      # 0: use full output stride, don't trim output to simulation time
      # 1: default
      value = if (doStopExtend) 0L else 1L
    )
  }

  #--- ....*** Set ncoutputs.tsv ------
  fname_ncouttsv <- file.path(
    dir_testrun_swinnc,
    "SW2_netCDF_output_variables.tsv"
  )

  #--- ....*** Set ncinputs.tsv ------
  fname_ncintsv <- file.path(
    dir_testrun_swinnc,
    "SW2_netCDF_input_variables.tsv"
  )

  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "all", value = 0L)
  toggleNCInputTSV(
    filename = fname_ncintsv,
    inkeys = c("inDomain", "inSpatial"),
    value = 1L
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = c("inDomain", "inDomain", "inSpatial", "inSpatial"),
    sw2vars = c(
      "domain",
      "progress_status",
      "latitude",
      "longitude"
    ),
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  valuesInputTSV <- list(
    ncDomainType = listTestRuns[k0, "inputType"],
    ncSiteName = sw_xyvars[["site"]],
    ncCRSName = paste0(
      "crs_",
      substr(listTestRuns[k0, "inputCRS"], 1L, 4L),
      "sc"
    ),
    ncCRSGridMappingName = sw_crs[[listTestRuns[k0, "inputCRS"]]][[
      "grid_mapping_name"
    ]],
    ncXAxisName = sw_xyvars[[listTestRuns[k0, "inputCRS"]]][[1L]],
    ncYAxisName = sw_xyvars[[listTestRuns[k0, "inputCRS"]]][[2L]]
  )

  varAttrSp <- list(
    coordinates = paste(
      valuesInputTSV[c("ncXAxisName", "ncYAxisName")],
      collapse = " "
    ),
    grid_mapping = valuesInputTSV[["ncCRSName"]]
  )

  #--- ......**** Modify nc-units in tsv ------
  usedUnits <- if (isSW2ExampleRun) {
    modifyNCUnitsTSV(
      fname_ncintsv,
      unitsOfSOILWAT2ExampleInputs,
      adjustUnits = NULL
    )
  } else {
    modifyNCUnitsTSV(fname_ncintsv, unitsOfSOILWAT2ExampleInputs)
  }

  #--- ..** Create domain and templates ------
  fname_template <- file.path(dir_testrun_swinnc, "domain_template.nc")
  fname_domain <- file.path(dir_testrun_swinnc, "domain.nc")

  fname_domainTemplate <- file.path(
    dir_domainTemplates,
    paste0(
      strsplit(listTestRuns[k0, "tag"], split = "_", fixed = TRUE)[[1L]][[1L]],
      ".nc"
    )
  )
  fname_inputTemplate <- file.path(
    dir_domainTemplates,
    paste0(
      paste(
        "dom",
        listTestRuns[k0, "inputType"],
        listTestRuns[k0, "inputSize"],
        substr(listTestRuns[k0, "inputCRS"], 1L, 4L),
        sep = "-"
      ),
      ".nc"
    )
  )

  #--- Use SOILWAT2 to create domain.nc
  if (!file.exists(fname_domain)) {
    res <- runSW2(
      sw2 = fname_sw2,
      path_inputs = dir_testRun,
      mode = swMode,
      nTasks = 1L, # single process to set up domain.nc
      mpiExecutor = mpiExecutor
    )

    unlink(file.path(dir_testRun, "logs"), recursive = TRUE)

    if (file.exists(fname_template)) {
      nc <- RNetCDF::open.nc(fname_template, write = TRUE)

      #--- ....*** Sites: fix location of sites ------
      # SOILWAT2 places them along a lower-left to upper-right diagonal of the
      # bounding box, but here we want to have different site locations
      if (!kDomIsGridded && nDomRuns > 1L) {
        crds <- sf::st_coordinates(domSites)

        for (kd in seq_len(2L)) {
          RNetCDF::var.put.nc(
            nc,
            variable = sw_xyvars[[domCRS]][[kd]],
            data = crds[, kd]
          )
        }
      }

      #--- ....*** Projected CRS: add geographic coordinates ------
      if (identical(domCRS, "projected")) {
        ksitesGeogsc <- sf::st_transform(
          domSites,
          crs = sw_crs[["geographic"]][["crs"]]
        )
        crds <- sf::st_coordinates(ksitesGeogsc)

        for (kd in seq_len(2L)) {
          RNetCDF::var.put.nc(
            nc,
            variable = sw_xyvars[["geographic"]][[kd]],
            data = array(crds[, kd], dim = nDomDims),
            count = nDomDims
          )
        }
      }

      RNetCDF::close.nc(nc)

      #--- ....*** Copy template to domain ------
      file.rename(from = fname_template, to = fname_domain) |> stopifnot()
    } else {
      # Copy from existing domain templates
      file.copy(
        from = fname_domainTemplate,
        to = fname_domain,
        copy.mode = TRUE,
        copy.date = TRUE
      ) |>
        stopifnot()
    }
  }

  #--- ....*** Copy domain to collection of templates ------
  if (!file.exists(fname_domainTemplate)) {
    file.copy(
      from = fname_domain,
      to = fname_domainTemplate,
      copy.mode = TRUE,
      copy.date = TRUE
    ) |>
      stopifnot()
  }

  stopifnot(file.exists(fname_inputTemplate))

  #--- ....*** Adjust domain to 0-360 longitude ------
  if (isTRUE(all.equal(listTestRuns[k0, "domainLonConvention"], 360.0))) {
    nc <- RNetCDF::open.nc(fname_domain, write = TRUE)

    tmp <- RNetCDF::var.get.nc(
      nc,
      variable = sw_xyvars[["geographic"]][[1L]],
      collapse = FALSE
    )
    RNetCDF::var.put.nc(
      nc,
      variable = sw_xyvars[["geographic"]][[1L]],
      data = 360.0 + tmp
    )

    hasBnds <- try(RNetCDF::var.inq.nc(nc, "lon_bnds"), silent = TRUE)
    if (!inherits(hasBnds, "try-error")) {
      RNetCDF::var.put.nc(
        nc,
        variable = "lon_bnds",
        data = 360.0 + RNetCDF::var.get.nc(nc, "lon_bnds", collapse = FALSE)
      )
    }

    RNetCDF::close.nc(nc)

    if (identical(listTestRuns[k0, "inputCRS"], "geographic")) {
      fname <- file.path(dir_testRun, "Input", "domain.in")
      setTxtInput(
        filename = fname,
        tag = "xmin_bbox",
        value = 360.0 + domBB[["xmin"]]
      )
      setTxtInput(
        filename = fname,
        tag = "xmax_bbox",
        value = 360.0 + domBB[["xmax"]]
      )
    }
  }

  #--- ....*** Adjust domain to subset ------
  if (!is.na(listTestRuns[k0, "domainSubset"])) {
    nc <- RNetCDF::open.nc(fname_domain, write = TRUE)

    tmp <- strsplit(listTestRuns[k0, "domainSubset"], split = ";", fixed = TRUE)
    domSubset <- as.integer(tmp[[1L]])
    stopifnot(length(domSubset) > 0L)

    domIds <- RNetCDF::var.get.nc(nc, variable = "domain", collapse = FALSE)
    domIds[!domIds %in% domSubset] <- NA

    RNetCDF::var.put.nc(nc, variable = "domain", data = domIds)

    RNetCDF::close.nc(nc)
  }

  #--- ....*** Adjust storage layout of domain ------
  if (!is.na(listTestRuns[k0, "domainStorage"])) {
    setStorageNC(
      filename = fname_domain,
      variable = "domain",
      storage = as.character(listTestRuns[k0, "domainStorage"])
    )
  }

  #------ . ------
  #--- Inputs ------
  dataType <- switch(
    EXPR = listTestRuns[k0, "inputVarType"],
    double = "NC_DOUBLE",
    float = "NC_FLOAT",
    stop(
      "Input variable type ",
      shQuote(listTestRuns[k0, "inputVarType"]),
      " is not implemented"
    )
  )

  #------ . ------
  #--- * Requested ncOutputs ------

  #--- ..** Packed output variables ------
  if (identical(listTestRuns[k0, "packOutput"], "yes")) {
    # Values for packing across a range [min, max] with
    #   * scale_factor = (max - min) / (2^bits - 2)
    #   * add_offset = (max + min) / 2
    # where NC_SHORT has 16 and NC_INT 32 bits;
    # this reserves the minimum packed value for the fill value
    # (NetCDF Users Guide, Best Practices, Packed Data Values)

    # Pack tasmax across the range of the example weather inputs
    # (min = -26.03, max = 33.85)
    setNCOutputTSV(
      filename = fname_ncouttsv,
      outkeys = "TEMP",
      sw2vars = "temp_max",
      values = list(
        "Output type" = "short",
        "Scale factor" = (33.85 - -26.03) / (2^16 - 2),
        "Add offset" = (33.85 + -26.03) / 2
      )
    )

    # Pack tgs across a fixed range [-30, 40] C with 1.6e-8 C resolution
    setNCOutputTSV(
      filename = fname_ncouttsv,
      outkeys = "TEMP",
      sw2vars = "surfaceAvg",
      values = list(
        "Output type" = "integer",
        "Scale factor" = 70 / (2^32 - 2),
        "Add offset" = 5
      )
    )

    # Pack vwc-bulk across its physical range [0, 1] with 2.3e-10 resolution
    setNCOutputTSV(
      filename = fname_ncouttsv,
      outkeys = "VWCBULK",
      sw2vars = "vwcBulk",
      values = list(
        "Output type" = "integer",
        "Scale factor" = 1 / (2^32 - 2),
        "Add offset" = 0.5
      )
    )
  }

  #------ . ------
  #--- * inTopo ------
  dir_topo <- file.path(dir_testrun_swinnc, "inTopo")
  dir.create(dir_topo, recursive = TRUE, showWarnings = FALSE)

  fname_topo <- file.path(dir_topo, "topo.nc")

  if (!file.exists(fname_topo)) {
    nDigsTopo <- 2L
    IntrinsicSiteParams <- round(
      swin@site@IntrinsicSiteParams,
      digits = nDigsTopo
    )

    copyInputTemplateNC(
      fname_topo,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_topo, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(nc, attributes = c(source = vSW2))

    #--- ..** inTopo: elevation ------
    u <- getModifiedNCUnits(usedUnits, "inTopo", "elevation")

    rSW2st::setVariableNCSW(
      nc,
      varName = "elevation",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = IntrinsicSiteParams[["Altitude"]],
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]]
    )

    #--- ..** inTopo: slope ------
    u <- getModifiedNCUnits(usedUnits, "inTopo", "slope")

    rSW2st::setVariableNCSW(
      nc,
      varName = "slope",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = IntrinsicSiteParams[["Slope"]],
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]],
      attributes = list(comment = "no slope = 0, vertical surface = 90")
    )

    #--- ..** inTopo: aspect ------
    val_aspect <- IntrinsicSiteParams[["Aspect"]]
    u <- getModifiedNCUnits(usedUnits, "inTopo", "aspect")

    rSW2st::setVariableNCSW(
      nc,
      varName = "aspect",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = if (rSOILWAT2::is_missing_weather(val_aspect)[1L, 1L]) {
          NA_real_
        } else {
          val_aspect
        },
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]],
      attributes = list(
        comment = paste(
          "surface azimuth angle (degrees): S=0, E=-90, N=180 or -180, W=90;",
          "ignored if slope = 0 or aspect takes a missing value"
        )
      )
    )

    RNetCDF::close.nc(nc)
  }

  #--- ..** inTopo: set ncinputs.tsv ------
  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "inTopo", value = 1L)

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inTopo",
    sw2vars = NULL,
    values = valuesInputTSV,
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inTopo",
    sw2vars = "indexSpatial",
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  #------ . ------
  #--- * inClimate ------
  nDigsClim <- 3L
  dir_climate <- file.path(dir_testrun_swinnc, "inClimate")
  dir.create(dir_climate, recursive = TRUE, showWarnings = FALSE)

  fname_climate <- file.path(dir_climate, "monthlyClimate.nc")

  if (!file.exists(fname_climate)) {
    Cloud <- swin@cloud@Cloud

    copyInputTemplateNC(
      fname_climate,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_climate, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(
      nc,
      attributes = c(
        source = vSW2,
        frequency = "month",
        featureType = "timeSeries"
      )
    )

    #--- ..** inClimate: month ------
    rSW2st::setAxisMonthClimatologyNCSW(
      nc,
      startYear = swin@years@StartYear,
      endYear = swin@years@EndYear
    )

    #--- ..** inClimate: cloudcov ------
    u <- getModifiedNCUnits(usedUnits, "inClimate", "cloudcov")

    rSW2st::setVariableNCSW(
      nc,
      varName = "cloudcov",
      long_name = "mean monthly cloud cover",
      dimensions = inDimNames[["clim"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(Cloud["SkyCoverPCT", , drop = TRUE], digits = nDigsClim),
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    #--- ..** inClimate: windspeed ------
    u <- getModifiedNCUnits(usedUnits, "inClimate", "windspeed")

    rSW2st::setVariableNCSW(
      nc,
      varName = "windspeed",
      long_name = "mean monthly wind speed",
      dimensions = inDimNames[["clim"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(Cloud["WindSpeed_m/s", , drop = TRUE], digits = nDigsClim),
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    #--- ..** inClimate: r_humidity ------
    u <- getModifiedNCUnits(usedUnits, "inClimate", "r_humidity")

    rSW2st::setVariableNCSW(
      nc,
      varName = "r_humidity",
      long_name = "mean monthly relative humidity",
      dimensions = inDimNames[["clim"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(Cloud["HumidityPCT", , drop = TRUE], digits = nDigsClim),
        otherValues = 10.0,
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    #--- ..** inClimate: snow_density ------
    u <- getModifiedNCUnits(usedUnits, "inClimate", "snow_density")

    rSW2st::setVariableNCSW(
      nc,
      varName = "snow_density",
      long_name = "mean monthly density of snowpack",
      dimensions = inDimNames[["clim"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(
          Cloud["SnowDensity_kg/m^3", , drop = TRUE],
          digits = nDigsClim
        ),
        otherValues = 1.0, # snow_density of 0 throws now an error
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    #--- ..** inClimate: n_rain_per_day ------
    u <- getModifiedNCUnits(usedUnits, "inClimate", "n_rain_per_day")

    rSW2st::setVariableNCSW(
      nc,
      varName = "n_rain_per_day",
      long_name = "mean monthly number of rain events per day",
      dimensions = inDimNames[["clim"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(
          Cloud["RainEvents_per_day", , drop = TRUE],
          digits = nDigsClim
        ),
        otherValues = NULL,
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    #--- ..** inClimate: shortWaveRad ------
    # Values represent daily global horizontal irradiation [MJ m-2 d-1]
    # (`desc_rsds = 0`); they are used only if the mean monthly shortwave
    # radiation flag in `weathsetup.in` is turned on.
    # Other sites/grid cells (located near the example site) receive 90% of
    # the example values (site-specific values that remain below
    # extraterrestrial irradiation)
    u <- getModifiedNCUnits(usedUnits, "inClimate", "shortWaveRad")
    tmpRSDS <- Cloud["ShortWR", , drop = TRUE]

    rSW2st::setVariableNCSW(
      nc,
      varName = "shortWaveRad",
      long_name = "mean monthly downward surface shortwave radiation",
      dimensions = inDimNames[["clim"]],
      # units in nc-inputs.tsv are NA because they depend on `desc_rsds`
      units = if (is.na(u[["ncVarUnitsModified"]])) {
        "MJ m-2 d-1"
      } else {
        u[["ncVarUnitsModified"]]
      },
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = round(tmpRSDS, digits = nDigsClim),
        otherValues = round(0.9 * tmpRSDS, digits = nDigsClim),
        usedUnits = u,
        dims = inDimCounts[["clim"]],
        dimPermutation = inDimPerms[["clim"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["clim"]]
    )

    RNetCDF::close.nc(nc)
  }

  #--- ..** inClimate: set ncinputs.tsv ------
  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "inClimate", value = 1L)

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inClimate",
    sw2vars = NULL,
    values = valuesInputTSV,
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inClimate",
    sw2vars = "indexSpatial",
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  #------ . ------
  #--- * inSoil-properties ------
  dir_soil <- file.path(dir_testrun_swinnc, "inSoil")
  dir.create(dir_soil, recursive = TRUE, showWarnings = FALSE)

  fname_soil <- file.path(dir_soil, "soil.nc")

  if (!file.exists(fname_soil)) {
    nDigsSoil <- 4L

    copyInputTemplateNC(
      fname_soil,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_soil, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(nc, attributes = c(source = vSW2))

    #--- ..** inSoil: vertical ------
    rSW2st::setAxisVerticalNCSW(nc, seq_len(nMaxSoilLayersTestRun))

    #--- ..** inSoil: hzdpt ------
    rSW2st::setVariableNCSW(
      nc,
      varName = "hzdpt",
      long_name = "depth to soil layer bottom",
      dimensions = inDimNames[["soil"]],
      units = "cm",
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = hzdptArrayTestRun,
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: hzthk ------
    rSW2st::setVariableNCSW(
      nc,
      varName = "hzthk",
      long_name = "thickness (width) of soil layer",
      dimensions = inDimNames[["soil"]],
      units = "cm",
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = hzthkArrayTestRun,
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: dbovendry ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "dbovendry")

    rSW2st::setVariableNCSW(
      nc,
      varName = "dbovendry",
      long_name = "density of the bulk soil",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(
          soilsTestRun[, "bulkDensity_g/cm^3", drop = TRUE],
          nDigsSoil
        ),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: fragvol ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "fragvol")

    rSW2st::setVariableNCSW(
      nc,
      varName = "fragvol",
      long_name = "coarse fragments in bulk soil",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(
          soilsTestRun[, "gravel_content", drop = TRUE],
          nDigsSoil
        ),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: sandtotal ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "sandtotal")

    rSW2st::setVariableNCSW(
      nc,
      varName = "sandtotal",
      long_name = "sand content in the less than 2 mm soil fraction",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(soilsTestRun[, "sand_frac", drop = TRUE], nDigsSoil),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: claytotal ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "claytotal")

    rSW2st::setVariableNCSW(
      nc,
      varName = "claytotal",
      long_name = "clay content in the less than 2 mm soil fraction",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(soilsTestRun[, "clay_frac", drop = TRUE], nDigsSoil),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: silttotal ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "silttotal")

    rSW2st::setVariableNCSW(
      nc,
      varName = "silttotal",
      long_name = "silt content in the less than 2 mm soil fraction",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(
          1.0 -
            (soilsTestRun[, "sand_frac", drop = TRUE] +
              soilsTestRun[, "clay_frac", drop = TRUE]),
          digits = nDigsSoil
        ),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: impermeability ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "impermeability")

    rSW2st::setVariableNCSW(
      nc,
      varName = "impermeability",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(
          soilsTestRun[, "impermeability_frac", drop = TRUE],
          nDigsSoil
        ),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: tsl ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "tsl")

    rSW2st::setVariableNCSW(
      nc,
      varName = "tsl",
      long_name = "soil temperature",
      dimensions = inDimNames[["soil"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      units = u[["ncVarUnitsModified"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = round(soilsTestRun[, "soilTemp_c", drop = TRUE], nDigsSoil),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: som ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "som")

    rSW2st::setVariableNCSW(
      nc,
      varName = "som",
      long_name = "soil organic matter",
      dimensions = inDimNames[["soil"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      units = u[["ncVarUnitsModified"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = rep(0.0, nMaxSoilLayersTestRun),
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: evc ------
    u <- getModifiedNCUnits(usedUnits, "inSoil", "evc")

    rSW2st::setVariableNCSW(
      nc,
      varName = "evc",
      long_name = "potential evaporation coefficient",
      dimensions = inDimNames[["soil"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunSoils(
        soilData = if (identical(listTestRuns[k0, "EstimateEvCo"], "no")) {
          round(soilsTestRun[, "EvapBareSoil_frac", drop = TRUE], nDigsSoil)
        } else {
          # test that estimation replaces this bogus value
          rep(999, nMaxSoilLayersTestRun)
        },
        usedUnits = u,
        dims = inDimCounts[["soil"]],
        dimPermutation = inDimPerms[["soil"]],
        idExampleSite = idInputExampleSite,
        nSoilLayersExampleSite = nSoilLayersDefault,
        type = listTestRuns[k0, "inputSoilProfile"],
        mixNonExampleSiteValues = TRUE
      ),
      count = inDimPermCounts[["soil"]]
    )

    #--- ..** inSoil: pft ------
    rSW2st::setAxisPFTsNCSW(nc, pfts)

    #--- ..** inSoil: trc ------
    rSW2st::setVariableNCSW(
      nc,
      varName = "trc",
      long_name = "potential transpiration coefficient",
      dimensions = inDimNames[["soilPFT1"]],
      units = "1",
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType
    )

    for (kpft in seq_len(npfts)) {
      cn <- paste0("trco", pfts[[kpft]], "_frac")
      cn <- paste0("TrCo_", pfts[[kpft]])
      trc <- if (identical(listTestRuns[k0, "EstimateTrCo"], "no")) {
        round(soilsTestRun[, cn, drop = TRUE], nDigsSoil)
      } else {
        # test that estimation replaces this bogus value
        rep(999, nMaxSoilLayersTestRun)
      }
      kstart <- c(
        kpft,
        rep(1L, length = length(inDimPermCounts[["soilPFT1"]]) - 1L)
      )[inDimPerms[["soilPFT1"]]]

      RNetCDF::var.put.nc(
        nc,
        variable = "trc",
        data = array(trc, dim = inDimCounts[["soilPFT1"]]) |>
          aperm(perm = inDimPerms[["soilPFT1"]]),
        start = kstart,
        count = inDimPermCounts[["soilPFT1"]]
      )

      var <- paste0("trc_", pfts[[kpft]])
      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste0(
          "potential ",
          pfts[[kpft]],
          "-transpiration coefficient"
        ),
        dimensions = inDimNames[["soil"]],
        units = "1",
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunSoils(
          soilData = trc,
          usedUnits = NULL,
          dims = inDimCounts[["soil"]],
          dimPermutation = inDimPerms[["soil"]],
          idExampleSite = idInputExampleSite,
          nSoilLayersExampleSite = nSoilLayersDefault,
          type = listTestRuns[k0, "inputSoilProfile"],
          mixNonExampleSiteValues = TRUE
        ),
        count = inDimPermCounts[["soil"]]
      )
    }

    RNetCDF::close.nc(nc)
  }

  #------ . ------
  #--- * inSoil-swrc ------
  fname_soil <- file.path(dir_soil, "swrcp.nc")

  if (!file.exists(fname_soil)) {
    copyInputTemplateNC(
      fname_soil,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_soil, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(nc, attributes = c(source = vSW2))

    #--- ..** inSoil: vertical ------
    rSW2st::setAxisVerticalNCSW(nc, seq_len(nMaxSoilLayersTestRun))

    #--- ..** inSoil: swrc[i] ------
    for (k in seq_len(ncol(pSWRCTestRun))) {
      var <- paste0("swrcp", k)
      ln <- switch(
        EXPR = k,
        "air-entry suction",
        "saturated volumetric water content for the matric component",
        "slope of the linear log-log retention curve (b)",
        "saturated hydraulic conductivity",
        var,
        var
      )
      u <- switch(
        EXPR = k,
        "cm",
        "cm cm-1",
        "1",
        "cm day-1",
        "1",
        "1"
      )

      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = ln,
        dimensions = inDimNames[["soil"]],
        units = u,
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunSoils(
          # No rounding of SWRCp inputs because reference uses internal PTF
          soilData = pSWRCTestRun[, k, drop = TRUE],
          usedUnits = NULL,
          dims = inDimCounts[["soil"]],
          dimPermutation = inDimPerms[["soil"]],
          idExampleSite = idInputExampleSite,
          nSoilLayersExampleSite = nSoilLayersDefault,
          type = listTestRuns[k0, "inputSoilProfile"],
          mixNonExampleSiteValues = TRUE
        ),
        count = inDimPermCounts[["soil"]],
        attributes = list(
          comment = paste(
            "Soil water release curve parameter",
            k,
            "(Campbell1974)"
          )
        )
      )
    }

    RNetCDF::close.nc(nc)
  }

  #------ . ------
  #--- ..** inSoil: set ncinputs.tsv ------
  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "inSoil", value = 1L)

  # Note: do not deactivate inputs from evc even if estimated
  # -> read bogus values for evco (to overwrite template values from soils.in)

  # Note: do not deactivate inputs from trc even if estimated
  # -> read bogus values for trco (to overwrite template values from soils.in)

  if (!identical(listTestRuns[k0, "inputsProvideSWRCp", drop = TRUE], "yes")) {
    # Deactivate inputs from SWRCp
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = rep("inSoil", ncol(pSWRCTestRun)),
      sw2vars = paste0("swrcpMineralSoil[", seq_len(ncol(pSWRCTestRun)), "]"),
      value = 0L
    )
  }

  if (identical(listTestRuns[k0, "pft", drop = TRUE], "dim")) {
    # Deactivate pft as variable (pft as dimension is activated)
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inSoil",
      sw2vars = paste(pfts, "transp_coeff", sep = "."),
      value = 0L
    )
  } else if (identical(listTestRuns[k0, "pft", drop = TRUE], "var")) {
    # Deactivate pft as dimension (pft as variable is activated)
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inSoil",
      sw2vars = "<veg>.transp_coeff",
      value = 0L
    )
  } else {
    stop(
      "pft test type ",
      shQuote(listTestRuns[k0, "pft", drop = TRUE]),
      " not implemented."
    )
  }

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inSoil",
    sw2vars = NULL,
    values = valuesInputTSV,
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inSoil",
    sw2vars = "indexSpatial",
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  #--- ..** inSoil: set siteparam.in ------
  fname <- file.path(dir_testRun, "Input", "siteparam.in")

  if (
    identical(
      listTestRuns[k0, "inputSoilProfile"],
      "variableSoilLayerThickness"
    )
  ) {
    setTxtInput(
      filename = fname,
      tag = "# 0 = depth/thickness of soil layers vary among sites/gridcells$",
      value = 0L, # change to 0 from default 1
      classic = TRUE
    )
  }

  if (identical(listTestRuns[k0, "EstimateEvCo"], "yes")) {
    # Activate estimation of evco
    setTxtInput(
      filename = fname,
      tag = "# 0 = Inputs for evco provided via \"soils.in\"",
      value = 1L, # change to 1 from default 0
      classic = TRUE
    )
  }

  if (identical(listTestRuns[k0, "EstimateTrCo"], "yes")) {
    # Activate estimation of trco
    setTxtInput(
      filename = fname,
      tag = "# 0 = Inputs for trco provided via \"soils.in\"",
      value = 1L, # change to 1 from default 0
      classic = TRUE
    )
  }

  if (identical(listTestRuns[k0, "inputsProvideSWRCp", drop = TRUE], "yes")) {
    # Activate inputs from SWRCp
    setTxtInput(
      filename = fname,
      tag = "# Are SWRC parameters for the mineral soil component",
      value = 1L, # change to 1 from default 0
      classic = TRUE
    )
  }

  if (identical(listTestRuns[k0, "dynTsoilBoundary"], "yes")) {
    # Activate slow-dynamic estimation of soil temperature boundary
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

  if (identical(listTestRuns[k0, "dynAlbedo"], "yes")) {
    # Activate dynamic surface albedo
    setTxtInput(
      filename = fname,
      tag = "# method for surface albedo",
      value = 1, # albedoDynamic1
      classic = TRUE
    )
  }

  #--- ..** inSoil: set soils.in ------
  # Add extra soil layers so that text input file represent maximum number
  # of soil layers
  if (
    identical(listTestRuns[k0, "inputSoilProfile"], "variableSoilLayerNumber")
  ) {
    fname <- file.path(dir_testRun, "Input", "soils.in")

    fin <- suppressWarnings(readLines(fname))

    # Count number of soil layers in "soils.in"
    nhas <- intersect(
      grep("(^#)", x = trimws(fin), invert = TRUE),
      which(nzchar(trimws(fin)))
    ) |>
      unique() |>
      length()

    if (nhas == nSoilLayersDefault && nExtraSoilLayers > 0L) {
      lid <- max(which(nzchar(fin))) # last line with values
      ids1 <- seq_len(lid)
      idsExtra <- seq(from = 0L - nExtraSoilLayers + 1L, to = 0L, by = 1L)

      fextra <- strsplit(fin[lid + idsExtra], split = "[ ]+")
      fextra <- lapply(fextra, function(x) x[nzchar(x)])
      stopifnot(length(unique(lengths(fextra))) == 1L)

      fextra <- mapply(
        function(sl, d) {
          c(as.character(d), sl[-1L])
        },
        fextra,
        cumsum(hzthkTestRun)[length(hzthkTestRun) + idsExtra],
        SIMPLIFY = FALSE
      )

      fin2 <- c(
        fin,
        vapply(fextra, paste, FUN.VALUE = NA_character_, collapse = " ")
      )

      writeLines(fin2, con = fname)
    }
  }

  #------ . ------
  #--- * inSite ------
  dir_site <- file.path(dir_testrun_swinnc, "inSite")
  dir.create(dir_site, recursive = TRUE, showWarnings = FALSE)
  nDigsSite <- 2L

  #--- ..** inSite: tas-clim ------
  fname_tasclim <- file.path(dir_site, "tas-clim.nc")

  if (
    !identical(listTestRuns[k0, "dynTsoilBoundary"], "yes") &&
      !file.exists(fname_tasclim)
  ) {
    tasclim <- round(
      swin@site@SoilTemperatureConstants[["ConstMeanAirTemp"]],
      digits = nDigsSite
    )

    copyInputTemplateNC(
      fname_tasclim,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_tasclim, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(nc, attributes = c(source = vSW2))

    u <- getModifiedNCUnits(usedUnits, "inSite", "tas")

    rSW2st::setVariableNCSW(
      nc,
      varName = "tas",
      long_name = "mean temperature",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      cell_methods = "time: mean within days time: mean over days",
      attributes = list(units_metadata = "temperature: on_scale"),
      dataType = dataType,
      values = createTestRunData(
        x = tasclim,
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]]
    )

    RNetCDF::close.nc(nc)
  }

  #--- ..** inSite: soil albedo parameters ------
  fname_soilalbedo <- file.path(dir_site, "albedosoil.nc")

  if (
    identical(listTestRuns[k0, "dynAlbedo"], "yes") &&
      !file.exists(fname_soilalbedo)
  ) {
    alpha_soil_dry <- round(swin@site@AlbedoSoilDry, digits = nDigsSite)
    alpha_soil_sat <- round(swin@site@AlbedoSoilSaturated, digits = nDigsSite)
    paramSoilAlbedoDarkening <- round(
      swin@site@AlbedoSoilDarkeningParameter,
      digits = nDigsSite
    )

    copyInputTemplateNC(
      fname_soilalbedo,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_soilalbedo, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(nc, attributes = c(source = vSW2))

    u <- getModifiedNCUnits(usedUnits, "inSite", "albsdry")
    rSW2st::setVariableNCSW(
      nc,
      varName = "albsdry",
      long_name = "dry soil albedo at zero moisture",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = alpha_soil_dry,
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]]
    )

    u <- getModifiedNCUnits(usedUnits, "inSite", "albssat")
    rSW2st::setVariableNCSW(
      nc,
      varName = "albssat",
      long_name = "saturated soil albedo",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = alpha_soil_sat,
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]]
    )

    u <- getModifiedNCUnits(usedUnits, "inSite", "albsdarkening")
    rSW2st::setVariableNCSW(
      nc,
      varName = "albsdarkening",
      long_name = "Parameter of soil darkening with moisture",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = paramSoilAlbedoDarkening,
        otherValues = 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["sp"]]
    )

    RNetCDF::close.nc(nc)
  }

  #--- ..** inSite: set ncinputs.tsv ------
  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "inSite", value = 1L)

  if (identical(listTestRuns[k0, "dynTsoilBoundary"], "yes")) {
    # Deactivate Tsoil_constant as input
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inSite",
      sw2vars = "Tsoil_constant",
      value = 0L
    )
  }

  if (!identical(listTestRuns[k0, "dynAlbedo"], "yes")) {
    # Deactivate soil albedo parameters as input
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inSite",
      sw2vars = c(
        "alpha_soil_dry",
        "alpha_soil_sat",
        "paramSoilAlbedoDarkening"
      ),
      value = 0L
    )
  }

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inSite",
    sw2vars = NULL,
    values = valuesInputTSV,
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inSite",
    sw2vars = "indexSpatial",
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  #--- ..** inSite: set siteparam.in ------
  fname <- file.path(dir_testRun, "Input", "siteparam.in")

  if (identical(listTestRuns[k0, "dynAlbedo"], "yes")) {
    # Soil albedo parameters from nc-inputs (not from txt-inputs)
    setTxtInput(
      filename = fname,
      tag = "# Soil albedo at zero moisture",
      value = 0L,
      classic = TRUE
    )
    setTxtInput(
      filename = fname,
      tag = "# Saturated soil albedo",
      value = 0L,
      classic = TRUE
    )
    setTxtInput(
      filename = fname,
      tag = "# Shape parameter for soil albedo darkening with moisture",
      value = 0L,
      classic = TRUE
    )
  }

  #------ . ------
  #--- * inVeg ------
  if (!listTestRuns[k0, "pft", drop = TRUE] %in% c("var", "dim")) {
    stop(
      "pft test type ",
      shQuote(listTestRuns[k0, "pft", drop = TRUE]),
      " not implemented."
    )
  }

  dir_veg <- file.path(dir_testrun_swinnc, "inVeg")
  dir.create(dir_veg, recursive = TRUE, showWarnings = FALSE)

  fname_vegVar <- file.path(dir_veg, "veg2.nc")
  fname_vegDim <- file.path(dir_veg, "vegPFT.nc")

  nDigsVeg <- 4L

  Composition <- swin@prod2@Composition # doesn't reproduce if rounded
  if ("Grasses" %in% names(Composition)) {
    # Update pft-related names with SOILWAT2 v8.3.0
    names(Composition) <- replaceOldNames(
      names(Composition),
      newNames = oldPfts0,
      oldNames = oldPfts2
    )
  }

  fcover_bg <- createTestRunData(
    x = Composition[["Bare Ground"]],
    otherValues = 0.0,
    usedUnits = getModifiedNCUnits(usedUnits, "inVeg", "fcover_bg"),
    dims = inDimCounts[["sp"]],
    dimPermutation = inDimPerms[["sp"]],
    spDims = inputSpDims,
    idExampleSite = idInputExampleSite
  )

  monVeg <- swin@prod2@MonthlyVeg
  if ("Grasses" %in% names(monVeg)) {
    # Update pft-related names with SOILWAT2 v8.3.0
    names(monVeg) <- replaceOldNames(
      names(monVeg),
      newNames = oldPfts0,
      oldNames = oldPfts2
    )
  }

  #--- * inVeg: pft as variables ------
  if (
    identical(listTestRuns[k0, "pft", drop = TRUE], "var") &&
      !file.exists(fname_vegVar)
  ) {
    copyInputTemplateNC(
      fname_vegVar,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_vegVar, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(
      nc,
      attributes = c(
        source = vSW2,
        frequency = "month",
        featureType = "timeSeries"
      )
    )

    #--- ..** inVeg: month ------
    rSW2st::setAxisMonthClimatologyNCSW(
      nc,
      startYear = swin@years@StartYear,
      endYear = swin@years@EndYear
    )

    #--- ..** inVeg: fcover_bg ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "fcover_bg")

    rSW2st::setVariableNCSW(
      nc,
      varName = "fcover_bg",
      long_name = "fractional cover of bare ground",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = fcover_bg,
      count = inDimPermCounts[["sp"]]
    )

    #--- ..** inVeg: fcover_[veg] ------
    for (k in seq_along(pfts)) {
      var <- paste0("fcover_", pfts[[k]])
      u <- getModifiedNCUnits(usedUnits, "inVeg", var)

      fcover_pft <- createTestRunData(
        x = Composition[[pfts[[k]]]],
        otherValues = if (k == 1L) 1.0 else 0.0,
        usedUnits = u,
        dims = inDimCounts[["sp"]],
        dimPermutation = inDimPerms[["sp"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      )

      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste("fractional cover of", pfts[[k]]),
        dimensions = inDimNames[["sp"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = fcover_pft,
        count = inDimPermCounts[["sp"]]
      )
    }

    #--- ..** inVeg: litter_[veg] ------
    for (k in seq_along(pfts)) {
      var <- paste0("litter_", pfts[[k]])
      u <- getModifiedNCUnits(usedUnits, "inVeg", var)

      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste("litter of", pfts[[k]]),
        dimensions = inDimNames[["clim"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunData(
          x = round(monVeg[[pfts[[k]]]][, "Litter"], nDigsVeg),
          otherValues = round(mean(monVeg[[pfts[[k]]]][, "Litter"]), nDigsVeg),
          usedUnits = u,
          dims = inDimCounts[["clim"]],
          dimPermutation = inDimPerms[["clim"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["clim"]]
      )
    }

    #--- ..** inVeg: biomass_[veg] ------
    for (k in seq_along(pfts)) {
      var <- paste0("biomass_", pfts[[k]])
      u <- getModifiedNCUnits(usedUnits, "inVeg", var)

      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste("total biomass of", pfts[[k]]),
        dimensions = inDimNames[["clim"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunData(
          x = round(monVeg[[pfts[[k]]]][, "Biomass"], nDigsVeg),
          otherValues = round(mean(monVeg[[pfts[[k]]]][, "Biomass"]), nDigsVeg),
          usedUnits = u,
          dims = inDimCounts[["clim"]],
          dimPermutation = inDimPerms[["clim"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["clim"]]
      )
    }

    #--- ..** inVeg: live_[veg] ------
    for (k in seq_along(pfts)) {
      var <- paste0("live_", pfts[[k]])
      u <- getModifiedNCUnits(usedUnits, "inVeg", var)

      # doesn't reproduce if rounded
      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste(
          "fraction of biomass of",
          pfts[[k]],
          "that is living"
        ),
        dimensions = inDimNames[["clim"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunData(
          x = monVeg[[pfts[[k]]]][, "Live_pct"],
          otherValues = mean(monVeg[[pfts[[k]]]][, "Live_pct"]),
          usedUnits = u,
          dims = inDimCounts[["clim"]],
          dimPermutation = inDimPerms[["clim"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["clim"]]
      )
    }

    #--- ..** inVeg: convLAI_[veg] ------
    for (k in seq_along(pfts)) {
      var <- paste0("convLAI_", pfts[[k]])
      u <- getModifiedNCUnits(usedUnits, "inVeg", var)

      rSW2st::setVariableNCSW(
        nc,
        varName = var,
        long_name = paste(
          "biomass needed to produce LAI = 1 of",
          pfts[[k]]
        ),
        dimensions = inDimNames[["clim"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        dataType = dataType,
        values = createTestRunData(
          x = round(monVeg[[pfts[[k]]]][, "LAI_conv"], nDigsVeg),
          otherValues = 250.0,
          usedUnits = u,
          dims = inDimCounts[["clim"]],
          dimPermutation = inDimPerms[["clim"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["clim"]]
      )
    }

    RNetCDF::close.nc(nc)
  }

  #------ . ------
  #--- * inVeg: pft as dimension ------
  if (
    identical(listTestRuns[k0, "pft", drop = TRUE], "dim") &&
      !file.exists(fname_vegDim)
  ) {
    copyInputTemplateNC(
      fname_vegDim,
      template = fname_inputTemplate,
      crsType = listTestRuns[k0, "inputCRS"],
      list_xyvars = sw_xyvars
    )

    nc <- RNetCDF::open.nc(fname_vegDim, write = TRUE)
    rSW2st::setGlobalAttributesNCSW(
      nc,
      attributes = c(
        source = vSW2,
        frequency = "month",
        featureType = "timeSeries"
      )
    )

    #--- ..** inVeg: month ------
    rSW2st::setAxisMonthClimatologyNCSW(
      nc,
      startYear = swin@years@StartYear,
      endYear = swin@years@EndYear
    )

    #--- ..** inVeg: pft ------
    rSW2st::setAxisPFTsNCSW(nc, pfts)

    #--- ..** inVeg: fcover_bg ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "fcover_bg")

    rSW2st::setVariableNCSW(
      nc,
      varName = "fcover_bg",
      long_name = "fractional cover of bare ground",
      dimensions = inDimNames[["sp"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = fcover_bg,
      count = inDimPermCounts[["sp"]]
    )

    #--- ..** inVeg: fcover ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "fcover")

    fcover_pfts <- createTestRunData(
      x = Composition[pfts],
      otherValues = c(1.0, rep(0.0, npfts - 1L)),
      usedUnits = u,
      dims = inDimCounts[["vegPFT"]],
      dimPermutation = inDimPerms[["vegPFT"]],
      spDims = inputSpDims,
      idExampleSite = idInputExampleSite
    )

    rSW2st::setVariableNCSW(
      nc,
      varName = "fcover",
      long_name = "fractional vegetation cover",
      dimensions = inDimNames[["vegPFT"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = fcover_pfts,
      count = inDimPermCounts[["vegPFT"]]
    )

    #--- ..** inVeg: litter ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "litter")

    rSW2st::setVariableNCSW(
      nc,
      varName = "litter",
      dimensions = inDimNames[["climPFT"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = vapply(
          monVeg[pfts],
          function(x) round(x[, "Litter", drop = TRUE], nDigsVeg),
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        otherValues = vapply(
          monVeg[pfts],
          function(x) {
            rep(round(mean(x[, "Litter", drop = TRUE]), nDigsVeg), nmonths)
          },
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        usedUnits = u,
        dims = inDimCounts[["climPFT"]],
        dimPermutation = inDimPerms[["climPFT"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["climPFT"]]
    )

    #--- ..** inVeg: biomass ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "biomass")

    rSW2st::setVariableNCSW(
      nc,
      varName = "biomass",
      long_name = "total biomass",
      dimensions = inDimNames[["climPFT"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = vapply(
          monVeg[pfts],
          function(x) round(x[, "Biomass", drop = TRUE], nDigsVeg),
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        otherValues = vapply(
          monVeg[pfts],
          function(x) {
            rep(round(mean(x[, "Biomass", drop = TRUE]), nDigsVeg), nmonths)
          },
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        usedUnits = u,
        dims = inDimCounts[["climPFT"]],
        dimPermutation = inDimPerms[["climPFT"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["climPFT"]]
    )

    #--- ..** inVeg: live fraction ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "live")

    rSW2st::setVariableNCSW(
      nc,
      varName = "live",
      long_name = "fraction of biomass that is living",
      dimensions = inDimNames[["climPFT"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        # doesn't reproduce if round
        x = vapply(
          monVeg[pfts],
          function(x) x[, "Live_pct", drop = TRUE],
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        otherValues = vapply(
          monVeg[pfts],
          function(x) {
            rep(mean(x[, "Live_pct", drop = TRUE]), nmonths)
          },
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        usedUnits = u,
        dims = inDimCounts[["climPFT"]],
        dimPermutation = inDimPerms[["climPFT"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["climPFT"]]
    )

    #--- ..** inVeg: convLAI ------
    u <- getModifiedNCUnits(usedUnits, "inVeg", "convLAI")

    rSW2st::setVariableNCSW(
      nc,
      varName = "convLAI",
      long_name = "biomass needed to produce LAI = 1",
      dimensions = inDimNames[["climPFT"]],
      units = u[["ncVarUnitsModified"]],
      coordinates = varAttrSp[["coordinates"]],
      grid_mapping = varAttrSp[["grid_mapping"]],
      dataType = dataType,
      values = createTestRunData(
        x = vapply(
          monVeg[pfts],
          function(x) round(x[, "LAI_conv", drop = TRUE], nDigsVeg),
          FUN.VALUE = rep(NA_real_, nmonths)
        ) |>
          t(),
        otherValues = 250.0,
        usedUnits = u,
        dims = inDimCounts[["climPFT"]],
        dimPermutation = inDimPerms[["climPFT"]],
        spDims = inputSpDims,
        idExampleSite = idInputExampleSite
      ),
      count = inDimPermCounts[["climPFT"]]
    )

    RNetCDF::close.nc(nc)
  }

  #------ . ------
  #--- ..** inVeg: set ncinputs.tsv ------
  toggleNCInputTSV(filename = fname_ncintsv, inkeys = "inVeg", value = 1L)

  if (identical(listTestRuns[k0, "pft", drop = TRUE], "dim")) {
    # Deactivate pft as variable (pft as dimension is activated)
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inVeg",
      sw2vars = c(
        "bareGround.fCover",
        apply(
          expand.grid(pfts, veg_params),
          MARGIN = 1L,
          FUN = paste,
          collapse = "."
        )
      ),
      ncFileNames = fname_vegVar,
      value = 0L
    )
  } else if (identical(listTestRuns[k0, "pft", drop = TRUE], "var")) {
    # Deactivate pft as dimension (pft as variable is activated)
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = "inVeg",
      sw2vars = c("bareGround.fCover", paste0("<veg>.", veg_params)),
      ncFileNames = fname_vegDim,
      value = 0L
    )
  }

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inVeg",
    sw2vars = NULL,
    ncFileNames = switch(
      EXPR = listTestRuns[k0, "pft", drop = TRUE],
      dim = fname_vegDim,
      var = fname_vegVar
    ),
    values = valuesInputTSV,
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  setNCInputTSV(
    filename = fname_ncintsv,
    testrun = listTestRuns[k0, , drop = TRUE],
    inkeys = "inVeg",
    sw2vars = "indexSpatial",
    list_xyvars = sw_xyvars,
    list_crs = sw_crs
  )

  #--- ..** inVeg: set veg.in ------
  fname <- file.path(dir_testRun, "Input", "veg.in")

  if (identical(listTestRuns[k0, "dynVegetation"], "yes")) {
    setTxtInput(
      filename = fname,
      tag = "# 0 - Use composition and biomass inputs from veg.in or veg.nc$",
      value = 2L,
      classic = TRUE
    )
  }

  #------ . ------
  #--- * inWeather ------
  dir_weather <- file.path(dir_testrun_swinnc, "inWeather")
  dir.create(dir_weather, recursive = TRUE, showWarnings = FALSE)

  useWeatherDatasets <- !listTestRuns[k0, "inWeather"] %in%
    c("sw2", "wGen", "wGenNC", "txt")

  ids1 <- which(inputWeatherTSV[["dataset"]] == listTestRuns[k0, "inWeather"])
  tmp <- sw_crs[[listTestRuns[k0, "inputCRS"]]][["grid_mapping_name"]]
  ids2 <- which(inputWeatherTSV[["ncCRSGridMappingName"]] == tmp)
  metaWeather <- inputWeatherTSV[intersect(ids1, ids2), , drop = FALSE]
  stopifnot(names(valuesInputTSV) %in% names(metaWeather))

  if (useWeatherDatasets) {
    metaWeather[["ncFileName"]] <- file.path(
      "..",
      "..",
      "..",
      basename(dir_dataraw),
      "inWeather",
      listTestRuns[k0, "inWeather"],
      "data",
      metaWeather[["ncFileName"]]
    )
  }

  ids <- grep("^nc*", names(metaWeather))
  weatherValuesInputTSV <- metaWeather[, ids, drop = FALSE]

  vars_weather <- metaWeather[["SW2 variable"]]
  vars_climate_deactivate <- NULL
  desc_rsds <- NULL
  impute_weather <- NULL
  fix_weather <- NULL
  # Daily humidity input of modified example weather (see below)
  humidityInput <- NULL

  stopifnot(
    !useWeatherDatasets || length(vars_weather) > 0L,
    anyDuplicated(vars_weather) == 0L
  )

  if (listTestRuns[k0, "inWeather"] %in% c("sw2", "wGenNC")) {
    #--- ..** inWeather sw2 (and wGenNC) ------
    vars_weather <- c("temp_max", "temp_min", "ppt")
    desc_rsds <- 0L # daily global horizontal irradiation

    # Modified example weather: daily humidity and missing air temperature
    # (same weather as the reference run, see script 00)
    dailyHumidity <- listTestRuns[k0, "dailyHumidity"]
    useModifiedWeather <- !identical(dailyHumidity, "no") ||
      identical(listTestRuns[k0, "missingTemp"], "yes")
    stopifnot(!useModifiedWeather || identical(calendarForcing, "standard"))

    if (!identical(dailyHumidity, "no")) {
      humidityInput <- switch(
        EXPR = dailyHumidity,
        hurs = list(
          sw2var = "r_humidity",
          ncVarName = "hurs",
          long_name = "relative humidity",
          units = "%",
          ncUnits = "%",
          otherValues = 50.0
        ),
        huss = list(
          sw2var = "spec_humidity",
          ncVarName = "huss",
          long_name = "specific humidity",
          units = "g kg-1",
          # CF canonical units, which SOILWAT2 converts to g kg-1
          ncUnits = "1",
          otherValues = 5.0
        )
      )
    }

    # Weather in one file (default), in yearly files (file names with one
    # year), or in files of several years (file names with first/last year)
    weatherStrideYears <- listTestRuns[k0, "weatherStrideYears"]
    useWeatherStride <- isTRUE(is.finite(weatherStrideYears))
    weatherStridePattern <- if (isTRUE(weatherStrideYears == 1L)) {
      "%4d"
    } else {
      "%4d-%4d"
    }
    valuesStrideTSV <- if (useWeatherStride) {
      list(
        ncFileName = paste0(
          "Input_nc/inWeather/weather_",
          weatherStridePattern,
          ".nc"
        ),
        ncStrideYears = weatherStrideYears,
        ncStrideStart = listTestRuns[k0, "weatherStrideStart"],
        # Data set without a known last year: last file ends with its stride
        ncStrideEnd = NA,
        ncStridePattern = weatherStridePattern
      )
    }

    weatherValuesInputTSV <- do.call(
      what = rbind,
      args = lapply(
        seq_along(vars_weather),
        function(k) {
          c(valuesInputTSV, valuesStrideTSV)
        }
      )
    )

    if (identical(calendar, "365_day")) {
      impute_weather <- 3L # use LOCF to handle fixed 365-day calendar of Daymet
    }

    fname_weather <- file.path(dir_weather, "weather.nc")

    if (!file.exists(fname_weather)) {
      nDigsMeteo <- 4L

      # Dynamic vegetation is undefined without precipitation (0 / 0):
      # use weather of example site at every site/gridcell
      useExampleWeatherEverywhere <- identical(
        listTestRuns[k0, "dynVegetation"],
        "yes"
      )

      xweather <- if (useModifiedWeather) {
        createTestWeather(
          as.data.frame(sweather[[calendarForcing]]),
          dailyHumidity = dailyHumidity,
          missingTemp = listTestRuns[k0, "missingTemp"],
          elevation = swin@site@IntrinsicSiteParams[["Altitude"]]
        )
      } else {
        sweather[[calendarForcing]]
      }

      tmax <- round(xweather[, "Tmax_C", drop = TRUE], digits = nDigsMeteo)
      tmin <- round(xweather[, "Tmin_C", drop = TRUE], digits = nDigsMeteo)
      ppt <- round(
        10.0 * xweather[, "PPT_cm", drop = TRUE],
        digits = nDigsMeteo
      )

      copyInputTemplateNC(
        fname_weather,
        template = fname_inputTemplate,
        crsType = listTestRuns[k0, "inputCRS"],
        list_xyvars = sw_xyvars
      )

      nc <- RNetCDF::open.nc(fname_weather, write = TRUE)
      rSW2st::setGlobalAttributesNCSW(
        nc,
        attributes = c(
          source = vSW2,
          frequency = "day",
          featureType = "timeSeries"
        )
      )

      #--- ....*** inWeather sw2: time ------
      rSW2st::setAxisTimeNCSW(
        nc,
        startYear = sweather[[calendarForcing]][1L, "Year", drop = TRUE],
        timeValues = seq_len(ntime[[calendarForcing]]) - 0.5, # midday
        calendar = calendar
      )

      #--- ....*** inWeather sw2: tasmax ------
      u <- getModifiedNCUnits(usedUnits, "inWeather", "tasmax")

      rSW2st::setVariableNCSW(
        nc,
        varName = "tasmax",
        long_name = "maximum air temperature",
        dimensions = inDimNames[["meteo"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        cell_methods = "time: maximum",
        attributes = list(units_metadata = "temperature: on_scale"),
        dataType = dataType,
        values = createTestRunData(
          x = tmax,
          otherValues = if (useExampleWeatherEverywhere) tmax else 20.0,
          usedUnits = u,
          dims = inDimCounts[["meteo"]],
          dimPermutation = inDimPerms[["meteo"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["meteo"]]
      )

      #--- ....*** inWeather sw2: tasmin ------
      u <- getModifiedNCUnits(usedUnits, "inWeather", "tasmin")

      rSW2st::setVariableNCSW(
        nc,
        varName = "tasmin",
        long_name = "minimum air temperature",
        dimensions = inDimNames[["meteo"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        cell_methods = "time: minimum",
        attributes = list(units_metadata = "temperature: on_scale"),
        dataType = dataType,
        values = createTestRunData(
          x = tmin,
          otherValues = if (useExampleWeatherEverywhere) tmin else 5.0,
          usedUnits = u,
          dims = inDimCounts[["meteo"]],
          dimPermutation = inDimPerms[["meteo"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["meteo"]]
      )

      #--- ....*** inWeather sw2: pr ------
      u <- getModifiedNCUnits(usedUnits, "inWeather", "pr")

      rSW2st::setVariableNCSW(
        nc,
        varName = "pr",
        long_name = "precipitation amount",
        dimensions = inDimNames[["meteo"]],
        units = u[["ncVarUnitsModified"]],
        coordinates = varAttrSp[["coordinates"]],
        grid_mapping = varAttrSp[["grid_mapping"]],
        cell_methods = "time: sum",
        dataType = dataType,
        values = createTestRunData(
          x = ppt,
          otherValues = if (useExampleWeatherEverywhere) ppt else 0.0,
          usedUnits = u,
          dims = inDimCounts[["meteo"]],
          dimPermutation = inDimPerms[["meteo"]],
          spDims = inputSpDims,
          idExampleSite = idInputExampleSite
        ),
        count = inDimPermCounts[["meteo"]]
      )

      #--- ....*** inWeather sw2: hurs or huss ------
      if (!is.null(humidityInput)) {
        rSW2st::setVariableNCSW(
          nc,
          varName = humidityInput[["ncVarName"]],
          long_name = humidityInput[["long_name"]],
          dimensions = inDimNames[["meteo"]],
          units = humidityInput[["ncUnits"]],
          coordinates = varAttrSp[["coordinates"]],
          grid_mapping = varAttrSp[["grid_mapping"]],
          cell_methods = "time: mean",
          dataType = dataType,
          values = createTestRunData(
            x = xweather[, humidityInput[["ncVarName"]], drop = TRUE],
            otherValues = humidityInput[["otherValues"]],
            usedUnits = list(
              originalUnits = humidityInput[["units"]],
              newUnits = humidityInput[["ncUnits"]]
            ),
            dims = inDimCounts[["meteo"]],
            dimPermutation = inDimPerms[["meteo"]],
            spDims = inputSpDims,
            idExampleSite = idInputExampleSite
          ),
          count = inDimPermCounts[["meteo"]]
        )
      }

      RNetCDF::close.nc(nc)

      #--- ....*** inWeather sw2: split into files of several years ------
      # File names span full strides ("ncStrideEnd" is NA); files contain
      # only years with weather data
      if (useWeatherStride) {
        yearsWeather <- sweather[[calendarForcing]][, "Year", drop = TRUE]
        endYearWeather <- listTestRuns[k0, "simEndYear"]
        startYearsFiles <- seq(
          from = listTestRuns[k0, "weatherStrideStart"],
          to = endYearWeather,
          by = weatherStrideYears
        )

        for (yr1 in startYearsFiles) {
          yr2 <- yr1 + weatherStrideYears - 1L
          fname_weatherFile <- if (identical(weatherStridePattern, "%4d")) {
            sprintf("weather_%4d.nc", yr1)
          } else {
            sprintf("weather_%4d-%4d.nc", yr1, yr2)
          }

          stopifnot(
            copyTimeSubsetNC(
              filename = file.path(dir_weather, fname_weatherFile),
              template = fname_weather,
              idsTime = which(yearsWeather >= yr1 & yearsWeather <= yr2),
              timeName = "time"
            )
          )
        }

        # Recreated (and split again) if script runs again
        unlink(fname_weather)
      }
    }

    if (!is.null(humidityInput)) {
      # Values of ncinputs.tsv (same file as the other weather variables)
      humidityInput[["valuesTSV"]] <- c(
        valuesInputTSV,
        if (is.null(valuesStrideTSV)) {
          list(ncFileName = "Input_nc/inWeather/weather.nc")
        } else {
          valuesStrideTSV
        },
        list(
          ncVarName = humidityInput[["ncVarName"]],
          ncVarUnits = humidityInput[["ncUnits"]],
          ncTAxisName = "time"
        )
      )
    }
  }

  if (identical(listTestRuns[k0, "inWeather"], "wGen")) {
    #--- ..** inWeather weather generator ------
    impute_weather <- 2L
    vars_weather <- NULL
  }

  if (identical(listTestRuns[k0, "inWeather"], "wGenNC")) {
    #--- ..** inWeather weather generator with nc weather variables ------
    # nc weather variables are active but not read
    impute_weather <- 2L
  }

  if (identical(listTestRuns[k0, "inWeather"], "txt")) {
    #--- ..** inWeather from txt files ------
    # Daily weather from the example's txt files ("Input/data_weather/"),
    # i.e., all nc weather variables are turned off
    vars_weather <- NULL
  }

  if (!is.na(listTestRuns[k0, "imputeWeather"])) {
    impute_weather <- as.integer(listTestRuns[k0, "imputeWeather"])
  }

  if (identical(listTestRuns[k0, "inWeather"], "gridMET")) {
    #--- ..** inWeather gridMET ------
    desc_rsds <- 1L # shortWaveRad is flux density over 24 hours
    vars_climate_deactivate <- c(
      "cloudcov",
      "windspeed",
      "r_humidity",
      "shortWaveRad"
    )
    fix_weather <- "fixPERCENT"
  }

  if (identical(listTestRuns[k0, "inWeather"], "MACAv2METDATA")) {
    #--- ..** inWeather MACAv2METDATA ------
    desc_rsds <- 1L # shortWaveRad is flux density over 24 hours
    vars_climate_deactivate <- c(
      "cloudcov",
      "windspeed",
      "r_humidity",
      "shortWaveRad"
    )
    # rhsmin > rhsmax occurs (e.g., 1983-09-14; independent bias correction)
    fix_weather <- c("fixMINMAX", "fixPERCENT")
  }

  if (identical(listTestRuns[k0, "inWeather"], "Daymet")) {
    #--- ..** inWeather Daymet ------
    desc_rsds <- 2L # shortWaveRad is flux density over daylight period
    vars_climate_deactivate <- c("cloudcov", "r_humidity", "shortWaveRad")
    impute_weather <- 3L # use LOCF to handle fixed 365-day calendar of Daymet
    fix_weather <- c("fixPERCENT", "fixMAXRSDS")
  }

  #--- . ------
  #--- ..** inWeather: set weathsetup.in ------
  fname <- file.path(dir_testRun, "Input", "weathsetup.in")

  if (!is.null(impute_weather)) {
    # Set missing weather imputation method
    setTxtInput(
      filename = fname,
      tag = "# 0 = use historical data only$",
      value = impute_weather,
      classic = TRUE
    )
  }

  if (!is.null(fix_weather)) {
    # Turn on corrections to daily weather input
    for (k in seq_along(fix_weather)) {
      setTxtInput(
        filename = fname,
        tag = switch(
          EXPR = fix_weather[[k]],
          fixMINMAX = "Swap min/max if min > max",
          fixPERCENT = "Reset percentages to 100% if > 100%",
          fixMAXRSDS = "Reset observed to extraterrestrial solar radiation"
        ),
        value = 1L,
        classic = TRUE
      )
    }
  }

  if (!is.null(desc_rsds)) {
    # Set radiation description
    setTxtInput(
      filename = fname,
      tag = "# Description of downward surface shortwave radiation",
      value = desc_rsds,
      classic = TRUE
    )
  }

  if (!is.null(vars_climate_deactivate)) {
    # Turn off mean monthly climate inputs
    for (kc in seq_along(vars_climate_deactivate)) {
      setTxtInput(
        filename = fname,
        tag = switch(
          EXPR = vars_climate_deactivate[[kc]],
          cloudcov = "# Mean monthly sky cover$",
          windspeed = "# Mean monthly wind speed$",
          r_humidity = "# Mean monthly relative humidity$",
          shortWaveRad = "# Mean monthly downward surface shortwave radiation",
          stop(vars_climate_deactivate[[kc]], " is not implemented.")
        ),
        value = 0L,
        classic = TRUE
      )
    }
  }

  if (identical(listTestRuns[k0, "monthlyRSDS"], "yes")) {
    # Turn on mean monthly shortwave radiation
    # (values from inClimate's `monthlyClimate.nc`)
    stopifnot(!"shortWaveRad" %in% vars_climate_deactivate)
    setTxtInput(
      filename = fname,
      tag = "# Mean monthly downward surface shortwave radiation",
      value = 1L,
      classic = TRUE
    )

    # Turn off cloud cover inputs so that cloud cover is estimated from
    # shortwave radiation (consistent short- and longwave radiation)
    stopifnot(!"cloudcov" %in% vars_weather)
    setTxtInput(
      filename = fname,
      tag = "# Mean monthly sky cover$",
      value = 0L,
      classic = TRUE
    )
  }

  if (!is.null(humidityInput)) {
    # Turn off mean monthly relative humidity (it overrides daily humidity)
    stopifnot(!"r_humidity" %in% vars_climate_deactivate)
    setTxtInput(
      filename = fname,
      tag = "# Mean monthly relative humidity$",
      value = 0L,
      classic = TRUE
    )
  }

  vars_weatherDaily <- c(vars_weather, humidityInput[["sw2var"]])

  if (!is.null(vars_weatherDaily)) {
    # Turn on daily weather inputs
    for (kw in seq_along(vars_weatherDaily)) {
      setTxtInput(
        filename = fname,
        tag = switch(
          EXPR = vars_weatherDaily[[kw]],
          temp_max = "# Maximum daily temperature \\[C\\]$",
          temp_min = "# Minimum daily temperature \\[C\\]$",
          ppt = "# Precipitation \\[cm\\]$",
          cloudcov = "# Cloud cover \\[\\%\\]$",
          windspeed = "# Wind speed \\[m/s\\]$",
          windspeed_east = "# Wind speed eastward component \\[m/s\\]$",
          windspeed_north = "# Wind speed northward component \\[m/s\\]$",
          r_humidity = "# Relative humidity \\[\\%\\]$",
          rmax_humidity = "# Maximum relative humidity \\[\\%\\]$",
          rmin_humidity = "# Minimum relative humidity \\[\\%\\]$",
          spec_humidity = "# Specific humidity \\[g kg-1\\]$",
          temp_dewpoint = "# Dew point temperature \\[C\\]$",
          actualVaporPressure = "# Actual vapor pressure \\[kPa\\]$",
          shortWaveRad = "# Downward surface shortwave radiation",
          stop(vars_weatherDaily[[kw]], " is not implemented.")
        ),
        value = 1L,
        classic = TRUE
      )
    }
  }

  #--- ..** inWeather: set ncinputs.tsv ------
  toggleNCInputTSV(
    filename = fname_ncintsv,
    inkeys = "inWeather",
    sw2vars = NULL,
    value = 0L
  )

  # Daily weather from txt files: all nc weather variables stay turned off
  useNCWeather <- !identical(listTestRuns[k0, "inWeather"], "txt")

  if (useNCWeather) {
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = rep("inWeather", times = 1L + length(vars_weatherDaily)),
      sw2vars = c("indexSpatial", vars_weatherDaily),
      value = 1L
    )
  }

  if (length(vars_climate_deactivate) > 0L) {
    toggleNCInputTSV(
      filename = fname_ncintsv,
      inkeys = rep("inClimate", times = length(vars_climate_deactivate)),
      sw2vars = vars_climate_deactivate,
      value = 0L
    )
  }

  stopifnot(length(vars_weather) == nrow(weatherValuesInputTSV))

  for (kw in seq_along(vars_weather)) {
    setNCInputTSV(
      filename = fname_ncintsv,
      testrun = listTestRuns[k0, , drop = TRUE],
      inkeys = "inWeather",
      sw2vars = vars_weather[[kw]],
      values = weatherValuesInputTSV[kw, ],
      list_xyvars = sw_xyvars,
      list_crs = sw_crs
    )
  }

  if (!is.null(humidityInput)) {
    setNCInputTSV(
      filename = fname_ncintsv,
      testrun = listTestRuns[k0, , drop = TRUE],
      inkeys = "inWeather",
      sw2vars = humidityInput[["sw2var"]],
      values = humidityInput[["valuesTSV"]],
      list_xyvars = sw_xyvars,
      list_crs = sw_crs
    )
  }

  if (useNCWeather) {
    setNCInputTSV(
      filename = fname_ncintsv,
      testrun = listTestRuns[k0, , drop = TRUE],
      inkeys = "inWeather",
      sw2vars = "indexSpatial",
      list_xyvars = sw_xyvars,
      list_crs = sw_crs
    )
  }

  #------ . ------
  #--- * Turn off nc inputs (inputs from txt files instead) ------
  if (!is.na(listTestRuns[k0, "ncInputsOff"])) {
    inkeysOff <- strsplit(
      listTestRuns[k0, "ncInputsOff"],
      split = ";",
      fixed = TRUE
    )[[1L]]
    stopifnot(
      length(inkeysOff) > 0L,
      !inkeysOff %in% c("inDomain", "inWeather")
    )

    toggleNCInputTSV(filename = fname_ncintsv, inkeys = inkeysOff, value = 0L)
  }

  #------ . ------
  #--- * Mean monthly climate of climate.in differs from nc inputs ------
  # Sites must use their nc climate inputs (not the template's `climate.in`),
  # also with daily weather from txt files
  if (identical(listTestRuns[k0, "txtClimateDiffers"], "yes")) {
    fname <- file.path(dir_testRun, "Input", "climate.in")
    setTxtClimate(fname, tag = "^# Sky cover", values = rep(5.0, 12L))
    setTxtClimate(fname, tag = "^# Wind speed", values = rep(9.0, 12L))
    setTxtClimate(
      fname,
      tag = "^# Relative humidity",
      values = rep(95.0, 12L)
    )
  }

  utils::setTxtProgressBar(pb, value = k0)
}

close(pb)


#------ . ------
#------ Report on creation of nc-testRuns ------
tmp <- list.dirs(dir_testRunsTemplates, recursive = FALSE)

cat(
  "Created ",
  min(length(tmp), nrow(listTestRuns)),
  " ncTestRuns ",
  "(requested ",
  nrow(listTestRuns),
  " out of ",
  nTotalTestRuns,
  ").",
  sep = "",
  fill = TRUE
)
#------ . ------
