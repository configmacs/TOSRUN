// tos lint: TL308 one-base-class
class CTL308A {I64 a;};
class CTL308B {I64 b;};
class CTL308C:CTL308A,CTL308B {  // expect: TL308
  I64 c;
};
