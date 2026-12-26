macro_rules! sym_table {
    ($(#[$meta:meta])* $name:ident { $($field:ident : $ty:ty = $symbol:literal),* $(,)? }) => {
        $(#[$meta])*
        pub(crate) struct $name {
            $(pub(crate) $field: $ty,)*
        }

        impl $name {
            pub(crate) fn load(library: &libloading::Library) -> Option<Self> {
                unsafe {
                    Some(Self {
                        $($field: crate::try_load_sym::<$ty>(library, $symbol)?,)*
                    })
                }
            }
        }
    };
}

pub(crate) use sym_table;
