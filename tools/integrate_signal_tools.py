#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Apply mjwgeek's Signal Tools overlays only to the dedicated DM32 build tree."""
from pathlib import Path
import subprocess
import sys


def integrate(tree):
    for script in ('upgrade_signal_scope', 'integrate_rf_capture', 'integrate_dtmf_rx',
                   'integrate_baseband_blocks', 'integrate_am_probe', 'integrate_rx_focus'):
        subprocess.run([sys.executable, Path(__file__).with_name(script + '.py'), tree],
                       cwd=tree, check=True)

    # Each TLE record uses at most 191 bytes. Twenty records plus the
    # existing 172-byte header fit in one 4096-byte bank (3992 bytes).
    # Preserve the three-bank transaction format and ten RF profiles.
    sat_header = tree / 'core/satellite/store.h'
    sat_source = sat_header.read_text()
    sat_anchor = '#define SATELLITE_STORE_MAX_RECORDS 10u'
    if sat_source.count(sat_anchor) != 1:
        raise RuntimeError('Satellite inventory capacity anchor mismatch')
    sat_header.write_text(sat_source.replace(sat_anchor,
        '#define SATELLITE_STORE_MAX_RECORDS 20u'))
    sat_store = tree / 'core/satellite/store.c'
    sat_source = sat_store.read_text()
    sat_anchor = '#define SAT_VERSION'
    if sat_source.count(sat_anchor) != 1:
        raise RuntimeError('Satellite bank layout anchor mismatch')
    sat_store.write_text(sat_source.replace(sat_anchor,
        '_Static_assert(SAT_MAX_DATA + SAT_HEADER_SIZE <= 4096u, "TLE bank capacity exceeded");\n'
        + sat_anchor))
    # Host limit rejection must follow the advertised capacity.
    sat_test = tree / 'tests/host/satelliteStoreTest.c'
    sat_source = sat_test.read_text()
    # The legacy simulated transfer helper held only ten records.
    # Match its buffer and protocol assertion to the new capacity.
    sat_source = sat_source.replace('transfer_data[10 * TEST_RECORD_MAX]',
        'transfer_data[SATELLITE_STORE_MAX_RECORDS * TEST_RECORD_MAX]')
    sat_source = sat_source.replace('get16(output + 2) == 10 &&',
        'get16(output + 2) == SATELLITE_STORE_MAX_RECORDS &&')
    sat_source = sat_source.replace('put16(begin + 1, 11);', 'put16(begin + 1, SATELLITE_STORE_MAX_RECORDS + 1u);')
    sat_source = sat_source.replace('put16(begin + 3, 11u * 144u);', 'put16(begin + 3, (SATELLITE_STORE_MAX_RECORDS + 1u) * 144u);')
    sat_source = sat_source.replace('int main(void)\n{', '''
static void test_expanded_inventory(void)
{
    sim_flash_create(FLASH_SIZE, &map);
    CHECK(storage_init());
    static uint8_t data[SATELLITE_STORE_MAX_RECORDS * TEST_RECORD_MAX];
    uint16_t length=0;
    for(unsigned i=0;i<SATELLITE_STORE_MAX_RECORDS;++i)
        length += make_record(data+length, 30000u+i,
            "012345678901234567890123456789012345678901234567",
            "26315.50000000");
    CHECK(install(data,length,SATELLITE_STORE_MAX_RECORDS,false,false,false));
    sim_flash_power_on();
    CHECK(storage_init());
    CHECK(satellite_store_count()==SATELLITE_STORE_MAX_RECORDS);
    for(unsigned i=0;i<SATELLITE_STORE_MAX_RECORDS;++i){
        satellite_record_t record;
        CHECK(satellite_store_get(i,&record));
        CHECK(record.catalog_id==30000u+i && record.name_length==48u);
    }
    /* A twenty-first record must not evict or corrupt the installed set. */
    uint8_t extra[TEST_RECORD_MAX];
    uint16_t extra_len=make_record(extra,31000u,"OVERFLOW","26315.50000000");
    uint16_t transaction=0, next=0;
    uint32_t crc=storage_crc32(0u,extra,extra_len);
    CHECK(satellite_store_transfer_begin(1u,extra_len,crc,false,&transaction)==SATELLITE_STORE_TRANSFER_OK);
    for(uint16_t off=0;off<extra_len;){
        uint16_t n=(uint16_t)(extra_len-off);
        if(n>59u)n=59u;
        CHECK(satellite_store_transfer_data(transaction,off,extra+off,n,&next)==SATELLITE_STORE_TRANSFER_OK);
        off=(uint16_t)(off+n);
        CHECK(next==off);
    }
    CHECK(next==extra_len);
    CHECK(satellite_store_transfer_commit(transaction,crc)==SATELLITE_STORE_TRANSFER_REFUSED);
    CHECK(satellite_store_transfer_abort(transaction)==SATELLITE_STORE_TRANSFER_OK);
    sim_flash_power_on();
    CHECK(storage_init());
    CHECK(satellite_store_count()==SATELLITE_STORE_MAX_RECORDS);
    for(unsigned i=0;i<SATELLITE_STORE_MAX_RECORDS;++i){
        satellite_record_t record;
        CHECK(satellite_store_get(i,&record));
        CHECK(record.catalog_id==30000u+i);
    }
    CHECK(sim_flash_violations()==0);
}

int main(void)
{''')
    sat_source = sat_source.replace('\ttest_first_install_recovery();',
        '\ttest_first_install_recovery();\n\ttest_expanded_inventory();')
    sat_test.write_text(sat_source)
    # DTMF memory is no longer the last Tools entry after APRS Scope.
    # Exercise its actual menu label rather than a fragile ordinal.
    ui_test = tree / 'tests/host/uiSignalToolsTest.c'
    ui_source = ui_test.read_text()
    ui_anchor = 'uint16_t row = tools->count() - 1u;\n\ttools->item(row, &item);\n\tCHECK(!strcmp(item.label, "DTMF"));'
    if ui_source.count(ui_anchor) != 1:
        raise RuntimeError('DTMF menu regression anchor mismatch')
    ui_test.write_text(ui_source.replace(ui_anchor, '''uint16_t row=0;
    for(;row<tools->count();++row){
        memset(&item,0,sizeof item);
        tools->item(row,&item);
        if(!strcmp(item.label,"DTMF"))break;
    }
    CHECK(row<tools->count());
    if(row==tools->count())return;'''))


if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
