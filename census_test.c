#include <assert.h>
#include <stdio.h>
#include "census_core.h"

int main(void) {
  CensusStats a, b, total;
  census_init(&a);
  census_init(&b);
  census_init(&total);

  census_record(&a, 0x00000001u, 0x00000001u, 0x00000000u);
  census_record(&a, 0x00000003u, 0x00000001u, 0x00000002u);
  assert(a.samples == 2u);
  assert(a.startUnion == 0x00000003u);
  assert(a.aintenUnion == 0x00000001u);
  assert(a.aintUnion == 0x00000002u);
  assert(census_touched(&a) == 0x00000003u);
  assert(a.hits[0] == 2u && a.hits[1] == 1u && a.hits[2] == 0u);

  /* Simulate capture touching channel 31 */
  census_record(&b, 0x80000000u, 0x80000000u, 0x00000000u);
  census_merge(&total, &a);
  census_merge(&total, &b);
  assert(total.samples == 3u);
  assert(census_touched(&total) == 0x80000003u);
  assert(total.hits[0] == 2u && total.hits[1] == 1u && total.hits[31] == 1u);

  /* CLI parsing */
  assert(census_parse_args("CENSUS.EXE") == 0);
  assert(census_parse_args("\"C:\\FWT\\CENSUS.EXE\"   ") == 0);
  assert(census_parse_args("CENSUS /W") == 30);
  assert(census_parse_args("CENSUS /w  ") == 30);
  assert(census_parse_args("CENSUS -w 60") == 60);
  assert(census_parse_args("CENSUS /W 1") == 1);
  assert(census_parse_args("CENSUS /W 300") == 300);
  assert(census_parse_args("CENSUS /W 0") == -1);
  assert(census_parse_args("CENSUS /W 301") == -1);
  assert(census_parse_args("CENSUS /X") == -1);
  assert(census_parse_args("CENSUS /W 10 extra") == -1);
  assert(census_parse_args("CENSUS /Wabc") == -1);

  printf("PASS: census_core\n");
  return 0;
}
