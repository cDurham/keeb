{ simavr }:
simavr.overrideAttrs (o: {
  postPatch = (o.postPatch or "") + ''
    f=$(find . -name avr_twi.c | head -1)
    substituteInPlace $f \
      --replace-fail '_avr_twi_delay_state(p, 0, TWI_REP_START)' '_avr_twi_delay_state(p, 2, TWI_REP_START)' \
      --replace-fail '_avr_twi_delay_state(p, 0, TWI_START)' '_avr_twi_delay_state(p, 2, TWI_START)' \
      --replace-fail '_avr_twi_delay_state(p, 0,' '_avr_twi_delay_state(p, 9,'
    substituteInPlace $f --replace-fail 'avr_clear_interrupt_if(avr, &p->twi, twint);' 'avr_clear_interrupt_if(avr, &p->twi, twint); if (v & 0x80) avr_regbit_clear(avr, p->twi.raised);'
    u=$(find . -name avr_usb.c | head -1)
    substituteInPlace $u \
      --replace-fail 'ep_state[5]' 'ep_state[7]' \
      --replace-fail 'num_endpoints = 5' 'num_endpoints = 7'
  '';
})
