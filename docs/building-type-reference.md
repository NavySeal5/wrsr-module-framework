# Building types and subtypes

The installed game (SOVIET64.exe SHA-256 prefix 3eb4649c01c6) has 81 base building type tags. The five DLC folders add GAS_STATION_COAL and ROCKET_TESTING. The files use 27 subtype tags. These are selection candidates. Each effect needs a separate check in the game.

The scan included 489 INI files in media_soviet/buildings_types and 416 building.ini files in media_soviet/dlc1 through dlc5. It counted distinct $TYPE_ and $SUBTYPE_ tags at the start of lines after optional spaces. It excluded Workshop items and render settings. One file, co_museum_pyramid.ini, declares both MONUMENT and ATTRACTION. The list does not assume which tag takes priority.

## Types by function

Add the prefix $TYPE_ to each name. The names retain the spelling in the files. The groups are for this review.

### Housing and care

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `LIVING` | `flats` | HOSTEL |
| `KINDERGARTEN` | `kindergarten` | — |
| `ORPHANAGE` | `orphanage` | — |
| `HOSPITAL` | `hospital` | — |

### Education and media

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `SCHOOL` | `school` | — |
| `UNIVERSITY` | `white_house` | MEDICAL, ROCKET_ASSEMBLY, SOVIET, TECHNICAL |
| `BROADCAST` | `rozhlas` | RADIO, TELEVISION |

### Shops and leisure

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `SHOP` | `okean` | RESTAURANT |
| `PUB` | `pub` | — |
| `KINO` | `kino` | — |
| `SPORT` | `dynamo` | — |
| `CHURCH` | `church` | — |
| `HOTEL` | `hotel` | — |
| `ATTRACTION` | `co_zoo` | — |
| `MONUMENT` | `K50` | — |
| `CAR_DEALER` | `h_dealer` | — |

### Government and safety

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `CITYHALL` | `cityhall` | — |
| `FIRESTATION` | `firestation` | — |
| `POLICE_STATION` | `police` | — |
| `SECRET_POLICE` | `secretpolice` | — |
| `COURT_HOUSE` | `court` | — |
| `PRISON` | `prison` | — |
| `POLLUTION_METER` | `pollution_meter` | — |

### Extraction and farming

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `MINE_COAL` | `coal_mine` | — |
| `MINE_IRON` | `iron_mine` | — |
| `MINE_BAUXITE` | `bauxite_mine` | — |
| `MINE_URANIUM` | `uranium_mine` | — |
| `MINE_GRAVEL` | `gravelmine` | — |
| `MINE_OIL` | `oil_mine` | — |
| `MINE_WOOD` | `woodcutting_post` | — |
| `FARM` | `farm` | — |
| `FIELD` | `field_big` | — |

### Industry and waste

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `FACTORY` | `sawmill` | — |
| `PRODUCTION_LINE` | `drydock` | AIRPLANE, HORSE_STUD, HORSE_WAGON, RAIL, ROAD, ROCKET_ASSEMBLY, ROCKET_ASSEMBLY_BIG, ROCKET_PARTS, ROCKET_PARTS_BIG, SHIP |
| `ROCKET_TESTING` | `rocket_engine_testing_facility_big` | — |
| `SCRAPYARD` | `scrapyard` | AIRPLANE, SHIP |
| `TRASH_CONTAINER` | `bigcontainerstand` | — |
| `GARBAGE_OFFICE` | `muddy_technical` | — |

### Power and heat

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `POWERPLANT` | `powerplant_gas` | — |
| `COOLING_TOWER` | `cooling_tower` | — |
| `TRANSFORMATOR` | `eletric_switch_low` | PRIORITY_1 |
| `SUBSTATION` | `eletric_substation` | — |
| `RAIL_TRAFO` | `rail_trafo` | ROAD, TRAM |
| `ELETRIC_IMPORT` | `eletric_transformator_customout` | — |
| `ELETRIC_EXPORT` | `foreign_eletric_player` | OWN_CUSTOM |
| `HEATING_PLANT` | `heating_solar` | — |
| `HEATING_SWITCH` | `heating_pumpingstation` | — |
| `HEATING_ENDSTATION` | `heating_endstation_big` | — |

### Water and sewage

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `MINE_WATER` | `water_well` | — |
| `MINE_WATER_SURFACE` | `water_to_water` | — |
| `WATER_PUMP` | `water_tower` | WATER_SWITCH |
| `WATER_TREATMENT` | `water_treatment` | — |
| `WATER_ENDSTATION` | `water_substation` | — |
| `SEWAGE_ENDSTATION` | `sewage_substation` | — |
| `SEWAGE_PUMP` | `sewage_pump` | — |
| `SEWAGE_TREATMENT` | `sewage_treatment_big` | — |
| `SEWAGE_DISCHARGE` | `sewage_discharge` | — |

### Construction and maintenance

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `CONSTRUCTION_OFFICE` | `construction1` | AIRPLANE |
| `CONSTRUCTION_OFFICE_RAIL` | `rail_construction_office` | — |
| `DEMOLITION_OFFICE` | `muddy_demolition` | AIRPLANE |
| `REPAIR_OFFICE` | `garage_big` | HORSE_WAGON |

### Freight and trade

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `STORAGE` | `silo1` | SPACE_FOR_VEHICLES |
| `CARGO_STATION` | `water_filling` | AIRPLANE, CABLEWAY, SHIP |
| `CONTAINER_FACILITY` | `container_packing` | — |
| `DISTRIBUTION_OFFICE` | `muddy_distribution` | — |
| `DISTRIBUTION_OFFICE_RAIL` | `historic_rdo` | — |
| `FORKLIFT_GARAGE` | `forklift_station` | — |
| `ENGINE` | `bulk_enginf` | CABLEWAY |
| `CUSTOMHOUSE` | `zoll_sahy` | AIR, AIRCUSTOM |
| `FOREIGN_PIPELINE_EXPORT` | `foreign_pipe_player` | — |

### Ground transport and access

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `PASSANGER_STATION` | `busstop` | AIRPLANE, CABLEWAY, METRO, SHIP, TRAM |
| `WAITING_STATION` | `h_end_station` | METRO, RAIL, ROAD, TRAM |
| `PARKING` | `parking_big` | — |
| `ROADDEPO` | `road_depo` | TRAM, TROLLEYBUS |
| `RAILDEPO` | `rail_depo` | — |
| `GAS_STATION` | `h_feeder1` | — |
| `GAS_STATION_COAL` | `coalingstation` | — |
| `TRAM_GATE` | `tram_gate` | — |
| `PEDESTRIAN_BRIDGE` | `gate_iron` | — |

### Ports and aviation

| Type | Example asset | Subtypes in the files |
| --- | --- | --- |
| `SHIP_DOCK` | `ship_dock` | — |
| `AIRPLANE_GATE` | `airport_road_connection` | — |
| `AIRPLANE_PARKING` | `heliport` | ROCKET_ASSEMBLY, ROCKET_ASSEMBLY_BIG |
| `AIRPLANE_TOWER` | `control_tower` | ROCKET_ASSEMBLY |

## Selector checks

- Check the subtype before applying effects to a type. Launch sites use AIRPLANE_PARKING with a rocket subtype. Restaurants use SHOP with RESTAURANT.
- Check capabilities when the subtype is insufficient. ENGINE includes conveyors, pipeline pumps and cableway poles. STORAGE includes different forms of storage.
- Use the production recipe to distinguish steel mills from other factories. Check that the input and output rules distinguish steel consumers from steel producers.
- See the [extension review](module-extension-review.md) for the decisions on profiles, selectors and providers.
